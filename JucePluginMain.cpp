#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include <thread>

#include "LanDiscovery.h"
#include "UdpAudio.h"
#include "AudioRingBuffer.h"

// =============================== Processor ================================
class CollabProcessor : public juce::AudioProcessor
{
public:
    CollabProcessor()
      : juce::AudioProcessor (BusesProperties()
            .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
            .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    {}

    const juce::String getName() const override { return "CollabPlugin (LAN + UDP)"; }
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

        // —— 启动 LAN 发现（后台） ——
        if (!lanStarted.exchange(true))
        {
            disco.onPeer = [this](const PeerInfo& p) {
                peerIp = p.ip; peerAudioPort = p.audioPort; lastPeerName = p.name;
                peerChanged.store(true);
            };
            std::thread([this]() {
                disco.start(55010, 55020, "LiveUser");
            }).detach();
        }

        // —— 配置 UDP 回调，并启动接收 ——
        udp.onPushFrames = [this](const float** src, int ch, int n) {
            if (!recvRing) return;
            // 写入接收环缓
            recvRing->write(src, ch, n);
        };
        udp.onPullFrames = [this](float** dst, int ch, int maxN) -> int {
            if (!sendRing || !monitoringSend.load()) return 0;
            return sendRing->read(dst, ch, maxN);
        };
        udp.startReceiver(55010, 2, sampleRate);
    }

    void releaseResources() override
    {
        udp.stop();
        disco.stop();
        lanStarted.store(false);
        sendRing.reset();
        recvRing.reset();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const int n = buffer.getNumSamples();
        const int numCh = buffer.getNumChannels();

        // —— 发送：把输入写到发送环缓（后台线程会拉取并发 UDP）——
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
        if (toOn && !senderStarted.load() && !peerIp.empty())
        {
            const bool ok = udp.startSender(peerIp, peerAudioPort, 2, sampleRate);
            senderStarted.store(ok);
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
             + "  (a:" + juce::String(peerAudioPort) + ")";
    }
    bool hasPeerChangedAndReset() { return peerChanged.exchange(false); }

    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

private:
    // 网络
    LanDiscovery disco;
    UdpAudio     udp;

    // 缓冲
    std::unique_ptr<AudioRingBuffer> sendRing, recvRing;

    // 状态
    std::atomic<bool> lanStarted{false};
    std::atomic<bool> monitoringSend{false};
    std::atomic<bool> monitoringRecv{true};
    std::atomic<bool> senderStarted{false};
    std::atomic<bool> peerChanged{false};

    std::string peerIp, lastPeerName;
    int peerAudioPort{55010};

    int sampleRate{48000}, blockSize{512};
};

// ================================ Editor ================================
class CollabEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CollabEditor (CollabProcessor& p) : juce::AudioProcessorEditor(p), proc(p)
    {
        setSize(460, 160);
        addAndMakeVisible(title);
        title.setText("LAN + UDP (prototype)", juce::dontSendNotification);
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

    void refresh()
    {
        // 这里可以加颜色状态（简单起见略）
    }

    CollabProcessor& proc;
    juce::Label title, peer;
    juce::TextButton btnSend, btnRecv;
};

juce::AudioProcessorEditor* CollabProcessor::createEditor() { return new CollabEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CollabProcessor(); }
