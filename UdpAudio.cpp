#include "UdpAudio.h"
#include "NetCompat.h"

#include <vector>
#include <algorithm> // std::clamp
#include <cmath>     // lrintf
#include <cstring>

static constexpr int kDefaultFramesPerPkt = 256; // 每包 256 帧 @ 48kHz ≈5.3ms

bool UdpAudio::startSender(const std::string& ip, int port)
{
    // 关闭已有 sender
    runTx.store(false);
    if (thTx.joinable()) thTx.join();
    if (sockSend != INVALID_SOCK) { do_shutdown(sockSend); CLOSESOCK(sockSend); sockSend = INVALID_SOCK; }

    // 建 UDP socket
    sockSend = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (sockSend == INVALID_SOCK) return false;
    setSendBuf(sockSend, 1 << 20); // 1MB 发送缓冲

    // 目的地址
    sockaddr_in dst{}; dst.sin_family = AF_INET;
    dst.sin_port = htons(static_cast<uint16_t>(port));
    if (::inet_pton(AF_INET, ip.c_str(), &dst.sin_addr) != 1)
    {
        CLOSESOCK(sockSend); sockSend = INVALID_SOCK; return false;
    }

    // 启动发送线程
    runTx.store(true);
    thTx = std::thread([this, dst]() mutable
    {
        const int chLocal = ch;
        const int framesMax = kDefaultFramesPerPkt;

        std::vector<std::vector<float>> buf(chLocal, std::vector<float>(framesMax));
        std::vector<float*> pull(chLocal);
        for (int c = 0; c < chLocal; ++c) pull[c] = buf[c].data();

        while (runTx.load())
        {
            int n = 0;
            if (onPullFrames)
                n = onPullFrames(pull.data(), chLocal, framesMax);

            if (n <= 0)
            {
                sleep_ms(5);
                continue;
            }

            // float [-1,1] -> int16 interleaved
            std::vector<int16_t> pcm(static_cast<size_t>(n) * chLocal);
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < chLocal; ++c)
                {
                    float v = std::clamp(pull[c][i], -1.0f, 1.0f);
                    pcm[static_cast<size_t>(i) * chLocal + c] =
                        static_cast<int16_t>(lrintf(v * 32767.0f));
                }

            ::sendto(sockSend,
                     reinterpret_cast<const char*>(pcm.data()),
                     static_cast<int>(pcm.size() * sizeof(int16_t)),
                     0,
                     reinterpret_cast<const sockaddr*>(&dst),
                     static_cast<socklen_t>(sizeof(dst)));
        }
    });

    return true;
}

bool UdpAudio::startReceiver(int port)
{
    // 关闭已有 receiver
    runRx.store(false);
    if (thRx.joinable()) thRx.join();
    if (sockRecv != INVALID_SOCK) { do_shutdown(sockRecv); CLOSESOCK(sockRecv); sockRecv = INVALID_SOCK; }

    sockRecv = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (sockRecv == INVALID_SOCK) return false;
    setRecvBuf(sockRecv, 1 << 20);        // 1MB 接收缓冲
    setRecvTimeoutMs(sockRecv, 200);      // 200ms 超时以便可退出

    sockaddr_in a{}; a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<uint16_t>(port));
    a.sin_addr.s_addr = htonl(INADDR_ANY);

    if (::bind(sockRecv, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0)
    {
        CLOSESOCK(sockRecv); sockRecv = INVALID_SOCK; return false;
    }

    runRx.store(true);
    thRx = std::thread([this]()
    {
        const int chLocal = ch;

        // 接收缓冲：最多一包 kDefaultFramesPerPkt
        const int framesMax = kDefaultFramesPerPkt;
        std::vector<int16_t> pkt(static_cast<size_t>(framesMax) * chLocal);

        while (runRx.load())
        {
            auto nbytes = ::recv(sockRecv,
                                 reinterpret_cast<char*>(pkt.data()),
                                 static_cast<int>(pkt.size() * sizeof(int16_t)),
                                 0);
            if (nbytes <= 0)
                continue;

            // 计算帧数并校验整包
            const int frames = static_cast<int>(nbytes) / static_cast<int>(sizeof(int16_t) * chLocal);
            if (frames <= 0) continue;

            std::vector<std::vector<float>> dec(chLocal, std::vector<float>(frames));
            for (int i = 0; i < frames; ++i)
                for (int c = 0; c < chLocal; ++c)
                    dec[c][i] = static_cast<float>(pkt[static_cast<size_t>(i) * chLocal + c]) / 32767.0f;

            if (onPushFrames)
            {
                std::vector<const float*> src(chLocal);
                for (int c = 0; c < chLocal; ++c) src[c] = dec[c].data();
                onPushFrames(src.data(), chLocal, frames);
            }
        }
    });

    return true;
}

void UdpAudio::stop()
{
    // 停发送
    runTx.store(false);
    if (thTx.joinable()) thTx.join();
    if (sockSend != INVALID_SOCK) { do_shutdown(sockSend); CLOSESOCK(sockSend); sockSend = INVALID_SOCK; }

    // 停接收
    runRx.store(false);
    if (thRx.joinable()) thRx.join();
    if (sockRecv != INVALID_SOCK) { do_shutdown(sockRecv); CLOSESOCK(sockRecv); sockRecv = INVALID_SOCK; }
}
