#pragma once
#include <string>
#include <thread>
#include <atomic>
#include <functional>

struct PeerInfo {
  std::string ip;
  std::string name;
  int audioPort = 0;
  int ctrlPort  = 0;
  std::string instanceId; 
};

class LanDiscovery {
public:
  std::function<void(const PeerInfo&)> onPeer;

  void start(int myAudioPort, int myCtrlPort, const std::string& myName);
  void stop();

private:
  std::thread thTx, thRx;
  std::atomic<bool> run{false};

  // 记录 socket，便于 stop() 时 shutdown/close
  [[maybe_unused]] int sockTx{-1};
  [[maybe_unused]] int sockRx{-1};
};
