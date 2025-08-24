#include "LanDiscovery.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

// ===== 发现使用的组播地址与端口（本地管理范围 239.255.x.x）=====
static constexpr int   DISC_PORT  = 55300;
static const char*     MCAST_ADDR = "239.255.77.77";

// 广播周期
static constexpr std::chrono::milliseconds kTxInterval{500};

// 简单文本协议： "CLB|<id>|<name>|<audioPort>|<ctrlPort>\n"
static std::string makeAd(const std::string& id, const std::string& name, int ap, int cp)
{
    // name 里避免出现分隔符 '|' 和换行
    std::string safe = name;
    for (char& c : safe) { if (c == '|' || c == '\n' || c == '\r') c = '_'; }
    char buf[256];
    std::snprintf(buf, sizeof(buf), "CLB|%s|%s|%d|%d\n", id.c_str(), safe.c_str(), ap, cp);
    return std::string(buf);
}

static bool parseAd(const char* data, size_t len,
                    std::string& id, std::string& name, int& ap, int& cp)
{
    std::string s(data, len);
    // 去掉末尾换行
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();

    // 前缀检查
    const std::string prefix = "CLB|";
    if (s.rfind(prefix, 0) != 0) return false;

    // 拆分
    std::vector<std::string> parts;
    size_t start = 0;
    for (;;)
    {
        size_t pos = s.find('|', start);
        if (pos == std::string::npos) { parts.push_back(s.substr(start)); break; }
        parts.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    // parts: ["CLB", "<id>", "<name>", "<ap>", "<cp>"]
    if (parts.size() != 5) return false;

    id   = parts[1];
    name = parts[2];
    try {
        ap = std::stoi(parts[3]);
        cp = std::stoi(parts[4]);
    } catch (...) { return false; }

    return true;
}

static std::string genInstanceId()
{
    std::random_device rd;
    std::mt19937_64 rng(static_cast<uint64_t>(rd()) ^ (uint64_t)time(nullptr));
    uint64_t v = rng();
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(v));
    return std::string(buf);
}

static int makeRecvSocket()
{
    int s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) return -1;

    int yes = 1;
    ::setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#ifdef SO_REUSEPORT
    ::setsockopt(s, SOL_SOCKET, SO_REUSEPORT, &yes, sizeof(yes));
#endif

    // 绑定到 DISC_PORT / ANY
    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(DISC_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0)
    {
        ::close(s);
        return -1;
    }

    // 加入组播
    ip_mreq mreq{};
    mreq.imr_multiaddr.s_addr = ::inet_addr(MCAST_ADDR);
    mreq.imr_interface.s_addr = htonl(INADDR_ANY);
    ::setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq));

    // 打开本机 loopback，确保同机多实例能互相收到
    unsigned char loop = 1;
    ::setsockopt(s, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop));

    // 非阻塞，方便线程退出
    int flags = ::fcntl(s, F_GETFL, 0);
    if (flags >= 0) ::fcntl(s, F_SETFL, flags | O_NONBLOCK);

    return s;
}

static int makeSendSocket()
{
    int s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) return -1;

    // 限制 TTL=1（只在本地网络）
    unsigned char ttl = 1;
    ::setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));

    // 同样打开 loopback（虽然 RX 那边已经打开，但这边开了更保险）
    unsigned char loop = 1;
    ::setsockopt(s, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop));

#ifdef SO_REUSEPORT
    int yes = 1;
    ::setsockopt(s, SOL_SOCKET, SO_REUSEPORT, &yes, sizeof(yes));
#endif
    return s;
}

void LanDiscovery::start(int myAudioPort, int myCtrlPort, const std::string& myName)
{
    if (run.exchange(true)) return;

    // 创建 socket
    sockRx = makeRecvSocket();
    sockTx = makeSendSocket();
    if (sockRx < 0 || sockTx < 0)
    {
        if (sockRx >= 0) ::close(sockRx);
        if (sockTx >= 0) ::close(sockTx);
        sockRx = sockTx = -1;
        run.store(false);
        return;
    }

    // 本实例随机 ID，用于“自嗅探”过滤（与 header 无耦合）
    const std::string myId = genInstanceId();
    const std::string ad   = makeAd(myId, myName, myAudioPort, myCtrlPort);

    // 发送端线程：周期性广播
    thTx = std::thread([this, ad]()
    {
        sockaddr_in maddr{};
        maddr.sin_family      = AF_INET;
        maddr.sin_port        = htons(DISC_PORT);
        maddr.sin_addr.s_addr = ::inet_addr(MCAST_ADDR);

        sockaddr_in loopback{};
        loopback.sin_family      = AF_INET;
        loopback.sin_port        = htons(DISC_PORT);
        loopback.sin_addr.s_addr = ::inet_addr("127.0.0.1");

        while (run.load())
        {
            // 组播发一份
            (void)::sendto(sockTx, ad.data(), ad.size(), 0,
                           reinterpret_cast<sockaddr*>(&maddr), static_cast<socklen_t>(sizeof(maddr)));
            // 同机保障：再单播一份到 127.0.0.1（有些环境依赖这一步）
            (void)::sendto(sockTx, ad.data(), ad.size(), 0,
                           reinterpret_cast<sockaddr*>(&loopback), static_cast<socklen_t>(sizeof(loopback)));

            std::this_thread::sleep_for(kTxInterval);
        }
    });

    // 接收端线程：解析广播并回调
    thRx = std::thread([this, myId]()
    {
        std::vector<char> buf(1024);
        for (;;)
        {
            if (!run.load()) break;

            sockaddr_in src{};
            socklen_t slen = static_cast<socklen_t>(sizeof(src));
            ssize_t n = ::recvfrom(sockRx, buf.data(), buf.size(), 0,
                                   reinterpret_cast<sockaddr*>(&src), &slen);
            if (n <= 0)
            {
                // 没数据/非阻塞，稍微等一下
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                continue;
            }

            std::string id, name;
            int ap = 0, cp = 0;
            if (!parseAd(buf.data(), static_cast<size_t>(n), id, name, ap, cp))
                continue;

            // 过滤自己
            if (id == myId) continue;

            PeerInfo p;
            p.ip        = ::inet_ntoa(src.sin_addr);
            p.name      = name;
            p.audioPort = ap;
            p.ctrlPort  = cp;
            p.instanceId = id;

            if (onPeer) onPeer(p);
        }
    });
}

void LanDiscovery::stop()
{
    if (!run.exchange(false)) return;

    // 关闭 socket 可以让 recvfrom/阻塞操作尽快返回
    if (sockRx >= 0) { ::shutdown(sockRx, SHUT_RDWR); ::close(sockRx); sockRx = -1; }
    if (sockTx >= 0) { ::shutdown(sockTx, SHUT_RDWR); ::close(sockTx); sockTx = -1; }

    if (thTx.joinable()) thTx.join();
    if (thRx.joinable()) thRx.join();
}
