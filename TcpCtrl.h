#pragma once

#include <functional>
#include <string>
#include <vector>
#include <atomic>
#include <thread>
#include <cstdint>

class TcpCtrl {
public:
  using ClipHandler = std::function<void(const std::string&, const std::vector<uint8_t>&)>;

  // 启动/停止服务器（与 JucePluginMain.cpp 中的调用保持一致）
  bool startServer(int port, ClipHandler onClip) noexcept;
  void stopServer() noexcept;

  // 提供 64 位主机序 <-> 大端序 的内联转换，避免 undefined-inline 警告
  static inline uint64_t hostToBE64(uint64_t x) noexcept {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return __builtin_bswap64(x);
#else
    return x;
#endif
  }

  static inline uint64_t be64ToHost(uint64_t x) noexcept {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return __builtin_bswap64(x);
#else
    return x;
#endif
  }

private:
  std::atomic<bool> running{false};
  int listenSock{-1};
  std::thread th;
  ClipHandler handler; // 保存回调
};
