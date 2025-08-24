// NetCompat.h
#pragma once
#include <cstdint>
#include <thread>
#include <chrono>

#if defined(_WIN32)
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #pragma comment(lib, "Ws2_32.lib")
  using socket_len_t = int;
  using sock_t = SOCKET;
  #define INVALID_SOCK INVALID_SOCKET
  #define CLOSESOCK closesocket
  static inline void ensureWSA(){
    static bool ok=false; if(!ok){ WSADATA w; WSAStartup(MAKEWORD(2,2), &w); ok=true; }
  }
  static inline void setRecvTimeoutMs(sock_t s, int ms){ DWORD t=ms; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&t, sizeof(t)); }
  static inline void setSendBuf(sock_t s, int bytes){ setsockopt(s, SOL_SOCKET, SO_SNDBUF, (const char*)&bytes, sizeof(bytes)); }
  static inline void setRecvBuf(sock_t s, int bytes){ setsockopt(s, SOL_SOCKET, SO_RCVBUF, (const char*)&bytes, sizeof(bytes)); }
  static inline void sleep_ms(int ms){ Sleep(ms); }
  static inline void do_shutdown(sock_t s){ shutdown(s, SD_BOTH); }
  // host -> big-endian 64
  static inline uint64_t hostToBE64(uint64_t x){
    uint32_t hi = htonl(static_cast<uint32_t>(x >> 32));
    uint32_t lo = htonl(static_cast<uint32_t>(x & 0xFFFFFFFFULL));
    return (static_cast<uint64_t>(lo) << 32) | hi;
  }
  using buf_len_t = int;
#else
  #include <sys/socket.h>
  #include <netinet/in.h>
  #include <arpa/inet.h>
  #include <unistd.h>
  #include <errno.h>
  using socket_len_t = socklen_t;
  using sock_t = int;
  #define INVALID_SOCK (-1)
  #define CLOSESOCK ::close
  static inline void ensureWSA() {}
  static inline void setRecvTimeoutMs(int s, int ms){
    timeval tv{}; tv.tv_sec=ms/1000; tv.tv_usec=(ms%1000)*1000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  }
  static inline void setSendBuf(int s, int bytes){ setsockopt(s, SOL_SOCKET, SO_SNDBUF, &bytes, sizeof(bytes)); }
  static inline void setRecvBuf(int s, int bytes){ setsockopt(s, SOL_SOCKET, SO_RCVBUF, &bytes, sizeof(bytes)); }
  static inline void sleep_ms(int ms){ std::this_thread::sleep_for(std::chrono::milliseconds(ms));}
  static inline void do_shutdown(int s){ shutdown(s, SHUT_RDWR); }
  #if defined(__APPLE__)
    #include <libkern/OSByteOrder.h>
    static inline uint64_t hostToBE64(uint64_t x){ return OSSwapHostToBigInt64(x); }
  #else
    #include <endian.h>
    static inline uint64_t hostToBE64(uint64_t x){ return htobe64(x); }
  #endif
  using buf_len_t = size_t;
#endif

// 统一 send/recv 第三个参数类型
static inline buf_len_t to_buf_len(size_t n){ return static_cast<buf_len_t>(n); }
