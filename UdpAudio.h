#pragma once
#include <atomic>
#include <thread>
#include <functional>
#include <string>
#include <vector>
#include "NetCompat.h"

class UdpAudio {
public:
  using PushCB = std::function<void(const float** src, int ch, int n)>;
  using PullCB = std::function<int(float** dst, int ch, int maxN)>;

  bool startSender(const std::string& ip, int port);
  bool startReceiver(int port);
  void stop();

  // 只保留这一处定义，带 noexcept
  void setFormat(int channels, int sampleRate) noexcept {
    ch = channels; sr = sampleRate;
  }

  PushCB onPushFrames;
  PullCB onPullFrames;

private:
  std::thread thTx, thRx;
  std::atomic<bool> runTx{false}, runRx{false};
  sock_t sockSend{INVALID_SOCK}, sockRecv{INVALID_SOCK};
  int ch{2}, sr{48000};
};
