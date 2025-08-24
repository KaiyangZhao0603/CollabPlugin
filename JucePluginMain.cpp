#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include <thread>
#include <vector>

#include "LanDiscovery.h"
#include "UdpAudio.h"
#include "AudioRingBuffer.h"
#include "TcpCtrl.h"

// =============================== Processor ================================
class CollabProcessor : public juce::AudioProcessor
{
public:
    CollabProcessor()
      : juce::AudioProcessor (BusesProperties()
            .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
            .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    {}

    const juce::String getName() const override { return "CollabPlugin (LAN + UDP + TCP)"; }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorParameter* getBypassParameter() const override { return nullptr; }

    int  getNumPrograms() override { return 1; }
    int  getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    void prepareToPlay (double sr, int bs) override
    {
        sampleRate = static_cast<int>(sr);
        blockSize  = bs;

        // 建立环形缓冲（2 秒容量）
        sendRing = std::make_unique<AudioRingBuffer>(2, sampleRate * 2);
        recvRing = std::make_unique<AudioRingBuffer>(2, sampleRate * 2);

        if (!lanStarted.exchange(true))
        {
            // —— 配置 UDP 回调 ——
            udp.onPushFrames = [this](const float** src, int ch, int n)
            {
                if (recvRing) recvRing->write(src, ch, n);
            };
            udp.onPullFrames = [this](float** dst, int ch, int maxN) -> int
            {
                if (!sendRing || !monitoringSend.load()) return 0;
                return sendRing->read(dst, ch, maxN);
            };

            // 告诉 UdpAudio 我们期望的通道数与采样率（你的 UdpAudio 有成员 ch/sr）
            udp.setFormat(2, sampleRate);

            // —— 尝试绑定 UDP 接收端口（冲突时回退）——
            auto tryStartUdpRx = [this](int p1, int p2) -> int
            {
                if (udp.startReceiver(p1)) return p1;
                if (udp.startReceiver(p2)) return p2;
                return 0;
            };
            myAudioPort = tryStartUdpRx(55010, 55012);

            // —— 启动 TCP 控制服务器（回调只做占位；冲突时回退）——
            auto onClip = [](const std::string& meta, const std::vector<uint8_t>& data)
            {
            #if JUCE_DEBUG
                DBG("[TcpCtrl] got clip meta=" + juce::String(meta.c_str())
                    + " bytes=" + juce::String((int) data.size()));
            #else
                (void)meta; (void)data; // Release 下避免未使用参数告警
            #endif
            };
            auto tryStartTcp = [this, &onClip](int p1, int p2) -> int
            {
                if (tcp.startServer(p1, onClip)) return p1;
                if (tcp.startServer(p2, onClip)) return p2;
                return 0;
            };
            myCtrlPort = tryStartTcp(55020, 55022);

            // —— LAN 发现（忽略自己；广播“实际占用的端口”）——
            disco.onPeer = [this](const PeerInfo& p)
            {
                if (p.audioPort == myAudioPort && p.ctrlPort == myCtrlPort)
                    return; // 忽略自己

                peerIp        = p.ip;
                peerAudioPort = p.audioPort;
                peerCtrlPort  = p.ctrlPort;
                lastPeerName  = p.name;
                peerChanged.store(true);
            };
            disco.start(/*myAudioPort*/ myAudioPort, /*myCtrlPort*/ myCtrlPort, "LiveUser");
        }
    }

    void releaseResources() override
    {
        // 停止顺序：音频 UDP → TCP → 发现
        udp.stop();
        tcp.stopServer();
        disco.stop();
        lanStarted.store(false);

        sendRing.reset();
        recvRing.reset();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const int n     = buffer.getNumSamples();
        const int numCh = buffer.getNumChannels();

        // —— 发送：输入写到发送环缓（后台线程会拉取并发 UDP）——
        if (monitoringSend.load() && sendRing)
        {
            const float* inL = buffer.getReadPointer(0);
            const float* inR = (numCh > 1 ? buffer.getReadPointer(1) : inL);
            const float* ins[2] = { inL, inR };
            sendRing->write(ins, 2, n);
        }

        // —— 接收：从环缓读，叠加到输出（-6 dB）——
        if (monitoringRecv.load() && recvRing)
        {
            float* outL = buffer.getWritePointer(0);
            float* outR = (numCh > 1 ? buffer.getWritePointer(1) : outL);
            float* outs[2] = { outL, outR };

            const int got = recvRing->read(outs, 2, n);
            for (int i = 0; i < got; ++i)
            {
                const size_t si = static_cast<size_t>(i);
                outL[si] = 0.5f * outL[si] + 0.5f * outs[0][si];
                if (numCh > 1) outR[si] = 0.5f * outR[si] + 0.5f * outs[1][si];
            }
        }
    }

    // ===== Control (给 UI 按钮用) =====
    void toggleSend()
    {
        const bool toOn = !monitoringSend.load();
        monitoringSend.store(toOn);

        // 开始发送时，若还没建 sender 且已经发现对端，则启动
        if (toOn && !senderStarted.load() && !peerIp.empty())
        {
            const bool ok = udp.startSender(peerIp, peerAudioPort); // ★ 两参版本
            senderStarted.store(ok);
           #if JUCE_DEBUG
            if (!ok) DBG("[Udp] startSender failed");
           #endif
        }
    }

    void toggleRecv()
    {
        monitoringRecv.store(!monitoringRecv.load());
    }

    juce::String getPeerDisplay() const
    {
        if (peerIp.empty()) return "waiting...";
        return juce::String(lastPeerName.c_str()) + " @ " + juce::String(peerIp.c_str())
             + "  (a:" + juce::String(peerAudioPort) + ", c:" + juce::String(peerCtrlPort) + ")";
    }

    bool hasPeerChangedAndReset() { return peerChanged.exchange(false); }

    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

private:
    // 网络
    LanDiscovery disco;
    UdpAudio     udp;
    TcpCtrl      tcp;

    // 缓冲
    std::unique_ptr<AudioRingBuffer> sendRing, recvRing;

    // 状态
    std::atomic<bool> lanStarted{false};
    std::atomic<bool> monitoringSend{false};
    std::atomic<bool> monitoringRecv{true};
    std::atomic<bool> senderStarted{false};
    std::atomic<bool> peerChanged{false};

    // 对端
    std::string peerIp, lastPeerName;
    int peerAudioPort{0};
    int peerCtrlPort{0};

    // 自己绑定到的端口（用于广播和“忽略自己”）
    int myAudioPort{0};
    int myCtrlPort{0};

    int sampleRate{48000}, blockSize{512};
};

// ================================ Editor ================================
class CollabEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CollabEditor (CollabProcessor& p) : juce::AudioProcessorEditor(p), proc(p)
    {
        setSize(480, 170);

        addAndMakeVisible(title);
        title.setText("LAN + UDP + TCP (prototype)", juce::dontSendNotification);
        title.setJustificationType(juce::Justification::centred);
        title.setColour(juce::Label::textColourId, juce::Colours::white);

        addAndMakeVisible(peer);
        peer.setText("waiting...", juce::dontSendNotification);
        peer.setColour(juce::Label::textColourId, juce::Colours::yellow);

        addAndMakeVisible(btnSend);
        btnSend.setButtonText("Send Monitor");
        btnSend.onClick = [this]{ proc.toggleSend(); refresh(); };

        addAndMakeVisible(btnRecv);
        btnRecv.setButtonText("Receive Mix");
        btnRecv.onClick = [this]{ proc.toggleRecv(); refresh(); };

        startTimerHz(4);
        refresh();
    }

    void paint(juce::Graphics& g) override { g.fillAll(juce::Colours::black); }

    void resized() override
    {
        auto r = getLocalBounds().reduced(10);
        title.setBounds(r.removeFromTop(28));
        r.removeFromTop(8);
        peer.setBounds(r.removeFromTop(24));
        r.removeFromTop(8);
        auto row = r.removeFromTop(32);
        btnSend.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(4));
        btnRecv.setBounds(row.reduced(4));
    }

private:
    void timerCallback() override
    {
        if (proc.hasPeerChangedAndReset())
            peer.setText(proc.getPeerDisplay(), juce::dontSendNotification);
    }

    void refresh() { /* 可加颜色状态 */ }

    CollabProcessor& proc;
    juce::Label title, peer;
    juce::TextButton btnSend, btnRecv;
};

juce::AudioProcessorEditor* CollabProcessor::createEditor() { return new CollabEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CollabProcessor(); }
