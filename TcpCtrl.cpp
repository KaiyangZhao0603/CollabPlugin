#include "TcpCtrl.h"
#include "NetCompat.h"

#include <cstdint>
#include <vector>
#include <string>
#include <algorithm>

bool TcpCtrl::sendClip(const std::string& ip, int port,
                       const std::string& metaJson,
                       const std::vector<uint8_t>& fileBytes)
{
    ensureWSA();

    sock_t s = ::socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCK) return false;

    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port   = htons(static_cast<uint16_t>(port));
    if (::inet_pton(AF_INET, ip.c_str(), &a.sin_addr) != 1) { CLOSESOCK(s); return false; }

    if (::connect(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) { CLOSESOCK(s); return false; }

    // 1) meta 长度（uint32, BE） + meta JSON
    uint32_t metaLenBE = htonl(static_cast<uint32_t>(metaJson.size()));
    if (::send(s, reinterpret_cast<const char*>(&metaLenBE), 4, 0) != 4) { CLOSESOCK(s); return false; }

    size_t sent = 0;
    while (sent < metaJson.size())
    {
        size_t chunk = std::min<size_t>(metaJson.size() - sent, 1 << 16);
        int n = ::send(s, metaJson.data() + sent, static_cast<int>(chunk), 0);
        if (n <= 0) { CLOSESOCK(s); return false; }
        sent += static_cast<size_t>(n);
    }

    // 2) 数据长度（uint64, BE） + 文件分片
    uint64_t dataLenBE = hostToBE64(static_cast<uint64_t>(fileBytes.size()));
    if (::send(s, reinterpret_cast<const char*>(&dataLenBE), 8, 0) != 8) { CLOSESOCK(s); return false; }

    size_t off = 0;
    while (off < fileBytes.size())
    {
        size_t chunk = std::min<size_t>(fileBytes.size() - off, 1 << 16);
        int n = ::send(s, reinterpret_cast<const char*>(fileBytes.data() + off), static_cast<int>(chunk), 0);
        if (n <= 0) { CLOSESOCK(s); return false; }
        off += static_cast<size_t>(n);
    }

    do_shutdown(s);
    CLOSESOCK(s);
    return true;
}
