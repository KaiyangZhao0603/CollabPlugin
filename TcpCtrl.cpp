#include "TcpCtrl.h"

#include <chrono>
#include <cstring>
#include <cerrno>

#if defined(__APPLE__) || defined(__linux__) || defined(__unix__)
  #include <unistd.h>
  #include <sys/socket.h>
  #include <netinet/in.h>
  #include <arpa/inet.h>
  #include <fcntl.h>
#else
  #error "This minimal TcpCtrl implementation only supports POSIX-like systems."
#endif

namespace {

// 读满 len 字节（阻塞式）；失败返回 false
bool recvAll(int sock, void* dst, size_t len) {
  auto* p = static_cast<char*>(dst);
  size_t off = 0;
  while (off < len) {
    const size_t remain = len - off;
    const ssize_t n = ::recv(sock, p + static_cast<ptrdiff_t>(off), remain, 0);
    if (n <= 0) return false; // 对端关闭或出错
    off += static_cast<size_t>(n);
  }
  return true;
}

// 发送满 len 字节（阻塞式）；失败返回 false
[[maybe_unused]] static bool sendAll(int sock, const void* src, size_t len) {
  const auto* p = static_cast<const char*>(src);
  size_t off = 0;
  while (off < len) {
    const size_t remain = len - off;
    const ssize_t n = ::send(sock, p + static_cast<ptrdiff_t>(off), remain, 0);
    if (n <= 0) return false;
    off += static_cast<size_t>(n);
  }
  return true;
}

} // namespace

bool TcpCtrl::startServer(int port, ClipHandler onClip) noexcept
{
  // 防止重复启动
  stopServer();

  handler = std::move(onClip);
  running.store(true);

  listenSock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (listenSock < 0) {
    running.store(false);
    return false;
  }

  // 端口复用
  {
    const int yes = 1;
    (void)::setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, &yes, static_cast<socklen_t>(sizeof(yes)));
  }

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(static_cast<uint16_t>(port));

  if (::bind(listenSock, reinterpret_cast<sockaddr*>(&addr), static_cast<socklen_t>(sizeof(addr))) < 0) {
    ::close(listenSock);
    listenSock = -1;
    running.store(false);
    return false;
  }

  if (::listen(listenSock, 4) < 0) {
    ::close(listenSock);
    listenSock = -1;
    running.store(false);
    return false;
  }

  // 接收线程
  th = std::thread([this]() {
    while (running.load()) {
      // accept 阻塞在这里；stopServer 会关闭 listenSock，从而唤醒
      int client = ::accept(listenSock, nullptr, nullptr);
      if (client < 0) {
        // 若被 stopServer() 关闭，则跳出
        if (!running.load()) break;

        // 其他临时性错误，稍等重试
#if defined(__APPLE__)
        usleep(10 * 1000);
#else
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
#endif
        continue;
      }

      // 处理单个连接：读取 metaLen(8) + dataLen(8) + meta + data
      // 长度均为大端序 uint64_t
      uint64_t metaLenBE = 0, dataLenBE = 0;
      bool ok = recvAll(client, &metaLenBE, sizeof(metaLenBE))
                && recvAll(client, &dataLenBE, sizeof(dataLenBE));

      if (ok) {
        const uint64_t metaLen = TcpCtrl::be64ToHost(metaLenBE);
        const uint64_t dataLen = TcpCtrl::be64ToHost(dataLenBE);

        // 简单限制，避免异常大包
        constexpr uint64_t kMaxMeta = 4ull * 1024 * 1024;     // 4 MB
        constexpr uint64_t kMaxData = 256ull * 1024 * 1024;   // 256 MB
        if (metaLen <= kMaxMeta && dataLen <= kMaxData) {
          std::string meta;
          meta.resize(static_cast<size_t>(metaLen));
          std::vector<uint8_t> data;
          data.resize(static_cast<size_t>(dataLen));

          ok = recvAll(client, meta.data(), static_cast<size_t>(metaLen))
               && recvAll(client, data.data(), static_cast<size_t>(dataLen));

          if (ok && handler) {
            try {
              handler(meta, data);
            } catch (...) {
              // 回调里异常直接吞掉，避免杀死接收线程
            }
          }
        }
      }

      ::shutdown(client, SHUT_RDWR);
      ::close(client);
    }
  });

  return true;
}

void TcpCtrl::stopServer() noexcept
{
  if (!running.exchange(false)) {
    // 本就没在跑
    return;
  }

  // 先关闭监听 socket，唤醒 accept
  if (listenSock >= 0) {
    ::shutdown(listenSock, SHUT_RDWR);
    ::close(listenSock);
    listenSock = -1;
  }

  if (th.joinable())
    th.join();

  handler = nullptr;
}
