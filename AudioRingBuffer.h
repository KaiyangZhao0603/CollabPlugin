// AudioRingBuffer.h
#pragma once
#include <vector>
#include <atomic>

struct AudioRingBuffer {
  AudioRingBuffer(int channels, int capacityFrames);

  // 从音频线程写入（单生产者）
  void write(const float** src, int numCh, int n);

  // 从网络线程读取（单消费者），返回实际读取的帧数
  int  read(float** dst, int numCh, int maxN);

private:
  // 注意：声明顺序决定初始化顺序
  int ch, cap;
  std::vector<std::vector<float>> buf;
  std::atomic<int> w{0}, r{0}; // 写指针 / 读指针（帧为单位，取模 cap）
};
