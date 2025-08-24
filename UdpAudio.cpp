#include "UdpAudio.h"
#include "NetCompat.h"

#include <vector>
#include <atomic>
#include <thread>
#include <algorithm>
#include <cmath>
#include <cstdint>

bool UdpAudio::startSender(const std::string& ip, int port)
{
    ensureWSA();

    // 若已在跑，先停
    stopSender();

    sockSend = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (sockSend == INVALID_SOCK) return false;

    setSendBuf(sockSend, 1 << 20);

    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port   = htons(static_cast<uint16_t>(port));
    if (::inet_pton(AF_INET, ip.c_str(), &dst.sin_addr) != 1) { CLOSESOCK(sockSend); sockSend = INVALID_SOCK; return false; }

    runSend.store(true);
    thSend = std::thread([this, dst]()
    {
        const int ch   = 2;
        const int maxN = 2048; // 一个包里最多的帧数

        std::vector<std::vector<float>> buf(ch, std::vector<float>(maxN));
        std::vector<float*> pull(ch);
        for (int c = 0; c < ch; ++c) pull[c] = buf[c].data();

        std::vector<int16_t> pcm;

        while (runSend.load())
        {
            int got = onPullFrames ? onPullFrames(pull.data(), ch, maxN) : 0;
            if (got > 0)
            {
                // float [-1,1] -> int16
                pcm.resize(static_cast<size_t>(got) * ch);
                for (int i = 0; i < got; ++i)
                {
                    for (int c = 0; c < ch; ++c)
                    {
                        float v = std::clamp(buf[c][i], -1.0f, 1.0f);
                        pcm[static_cast<size_t>(i) * ch + c] = static_cast<int16_t>(lrintf(v * 32767.0f));
                    }
                }

                ::sendto(sockSend,
                         reinterpret_cast<const char*>(pcm.data()),
                         to_buf_len(pcm.size() * sizeof(int16_t)),
                         0,
                         reinterpret_cast<const sockaddr*>(&dst),
                         sizeof(dst));
            }
            else
            {
                sleep_ms(2);
            }
        }
    });

    return true;
}

bool UdpAudio::startReceiver(int port)
{
    ensureWSA();

    stopReceiver();

    sockRecv = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (sockRecv == INVALID_SOCK) return false;

    setRecvBuf(sockRecv, 1 << 20);
    setRecvTimeoutMs(sockRecv, 200);

    sockaddr_in a{};
    a.sin_family      = AF_INET;
    a.sin_port        = htons(static_cast<uint16_t>(port));
    a.sin_addr.s_addr = INADDR_ANY;

    if (::bind(sockRecv, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0)
    {
        CLOSESOCK(sockRecv);
        sockRecv = INVALID_SOCK;
        return false;
    }

    runRecv.store(true);
    thRecv = std::thread([this]()
    {
        const int ch   = 2;
        const int maxN = 2048;

        std::vector<int16_t> pkt(static_cast<size_t>(maxN) * ch);
        std::vector<std::vector<float>> dec;

        while (runRecv.load())
        {
            auto byteCap = pkt.size() * sizeof(int16_t);

            auto n = ::recv(sockRecv,
                            reinterpret_cast<char*>(pkt.data()),
                            to_buf_len(byteCap),
                            0);

            if (n <= 0) continue;

            int frames = static_cast<int>(n / static_cast<int>(ch * sizeof(int16_t)));
            if (frames <= 0) continue;

            dec.assign(ch, std::vector<float>(frames));
            for (int i = 0; i < frames; ++i)
                for (int c = 0; c < ch; ++c)
                    dec[c][i] = static_cast<float>(pkt[static_cast<size_t>(i) * ch + c]) / 32767.0f;

            if (onPushFrames)
            {
                std::vector<const float*> src(ch);
                for (int c = 0; c < ch; ++c) src[c] = dec[c].data();
                onPushFrames(src.data(), ch, frames);
            }
        }
    });

    return true;
}

void UdpAudio::stopSender()
{
    runSend.store(false);
    if (sockSend != INVALID_SOCK) { do_shutdown(sockSend); CLOSESOCK(sockSend); sockSend = INVALID_SOCK; }
    if (thSend.joinable()) thSend.join();
}

void UdpAudio::stopReceiver()
{
    runRecv.store(false);
    if (sockRecv != INVALID_SOCK) { do_shutdown(sockRecv); CLOSESOCK(sockRecv); sockRecv = INVALID_SOCK; }
    if (thRecv.joinable()) thRecv.join();
}

void UdpAudio::stop()
{
    stopSender();
    stopReceiver();
}
