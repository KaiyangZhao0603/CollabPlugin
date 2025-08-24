#pragma once
#include <functional>
#include <atomic>
#include <thread>
#include <string>
#include <vector>
#include <cstdint>

class UdpAudio {
public:
  // 拉取待发送音频：dst[ch][n]，返回实际帧数
  std::function<int(float** dst, int ch, int maxN)> onPullFrames;
  // 推入接收到的音频：src[ch][n]
  std::function<void(const float** src, int ch, int n)> onPushFrames;

  bool startReceiver(int port, int channels = 2, int sampleRate = 48000);
  bool startSender(const std::string& ip, int port, int channels = 2, int sampleRate = 48000);
  void stop();

private:
  // 线程 & socket
  std::thread thRecv, thSend;
  std::atomic<bool> runRecv{false}, runSend{false};
  int sockRecv{-1}, sockSend{-1};

  // 参数
  int ch{2}, sr{48000};
  std::string destIp; int destPort{0};

  // 工具
  static void floatToPCM16(const std::vector<std::vector<float>>& in, std::vector<int16_t>& out, int ch, int n);
  static void pcm16ToFloat(const std::vector<int16_t>& in, std::vector<std::vector<float>>& out, int ch, int n);
};
