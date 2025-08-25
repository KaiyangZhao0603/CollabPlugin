#include "LanDiscovery.h"
#include "NetCompat.h"

#include <thread>
#include <atomic>
#include <cstdio>
#include <string>

void LanDiscovery::start(int myAudioPort, int myCtrlPort, const std::string& myName)
{
    stop();
    ensureWSA();
    run.store(true);

    // 发送线程：每 0.8s 组播一次
    thTx = std::thread([this, myName, myAudioPort, myCtrlPort]()
    {
        sock_t s = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (s == INVALID_SOCK) return;

        int ttl = 1;
        setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, reinterpret_cast<const char*>(&ttl), sizeof(ttl));

        sockaddr_in m{};
        m.sin_family = AF_INET;
        m.sin_port   = htons(55000);
        ::inet_pton(AF_INET, "239.255.0.1", &m.sin_addr);

        char buf[256]{};

        while (run.load())
        {
            int n = std::snprintf(buf, sizeof(buf), "HELLO;%s;%d;%d", myName.c_str(), myAudioPort, myCtrlPort);

            ::sendto(s,
                     buf,
                     to_buf_len(static_cast<size_t>(n)),
                     0,
                     reinterpret_cast<const sockaddr*>(&m),
                     sizeof(m));

            sleep_ms(800);
        }

        CLOSESOCK(s);
    });

    // 接收线程：加入组播组，接收 HELLO
    thRx = std::thread([this]()
    {
        sock_t s = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (s == INVALID_SOCK) return;

        int yes = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));

        sockaddr_in addr{};
        addr.sin_family      = AF_INET;
        addr.sin_port        = htons(55000);
        addr.sin_addr.s_addr = INADDR_ANY;

        if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0)
        {
            CLOSESOCK(s);
            return;
        }

        ip_mreq mreq{};
        ::inet_pton(AF_INET, "239.255.0.1", &mreq.imr_multiaddr);
        mreq.imr_interface.s_addr = INADDR_ANY;
        setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, reinterpret_cast<const char*>(&mreq), sizeof(mreq));

        setRecvTimeoutMs(s, 1000);

        char buf[256]{};
        sockaddr_in from{};
        socket_len_t fl = sizeof(from);

        while (run.load())
        {
            auto n = ::recvfrom(s,
                                buf,
                                to_buf_len(sizeof(buf) - 1),
                                0,
                                reinterpret_cast<sockaddr*>(&from),
                                &fl);

            if (n <= 0) continue;

            buf[static_cast<size_t>(n)] = 0;

            // 解析 "HELLO;name;audioPort;ctrlPort"
            PeerInfo p{};
            char name[128]{};
            int  ap = 0, cp = 0;

            if (std::sscanf(buf, "HELLO;%127[^;];%d;%d", name, &ap, &cp) == 3)
            {
                char ipbuf[INET_ADDRSTRLEN]{};
                ::inet_ntop(AF_INET, &from.sin_addr, ipbuf, sizeof(ipbuf));
                p.ip = ipbuf; p.audioPort = ap; p.ctrlPort = cp; p.name = name;
                if (onPeer) onPeer(p);
            }
        }

        CLOSESOCK(s);
    });
}

void LanDiscovery::stop()
{
    run.store(false);
    if (thTx.joinable()) thTx.join();
    if (thRx.joinable()) thRx.join();
}
