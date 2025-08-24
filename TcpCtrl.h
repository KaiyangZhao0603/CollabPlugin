// TcpCtrl.h
#pragma once
#include <string>
#include <vector>
struct TcpCtrl {
  bool sendClip(const std::string& ip, int port,
                const std::string& metaJson,
                const std::vector<uint8_t>& fileBytes);
  // TODO: listen() + accept() + receive loop（下一步再加）
};
