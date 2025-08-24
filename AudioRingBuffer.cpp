// AudioRingBuffer.cpp
#include "AudioRingBuffer.h"
#include <algorithm>

AudioRingBuffer::AudioRingBuffer(int channels, int capacityFrames)
: ch(channels),
  cap(capacityFrames),
  buf(static_cast<size_t>(channels), std::vector<float>(static_cast<size_t>(capacityFrames))) {}

// 单生产者：把 src[chan][i] 写入环缓
void AudioRingBuffer::write(const float** src, int numCh, int n)
{
  const int wi = w.load(std::memory_order_relaxed);

  for (int i = 0; i < n; ++i) {
    const size_t idx = static_cast<size_t>((wi + i) % cap);
    for (int c = 0; c < ch && c < numCh; ++c) {
      buf[static_cast<size_t>(c)][idx] = src[c][i];
    }
  }

  w.store((wi + n) % cap, std::memory_order_release);
}

// 单消费者：从环缓读到 dst[chan][i]，返回读取的帧数
int AudioRingBuffer::read(float** dst, int numCh, int maxN)
{
  const int wi = w.load(std::memory_order_acquire);
  const int ri = r.load(std::memory_order_relaxed);

  const int avail = (wi - ri + cap) % cap;
  const int n = std::min(avail, maxN);

  for (int i = 0; i < n; ++i) {
    const size_t idx = static_cast<size_t>((ri + i) % cap);
    for (int c = 0; c < ch && c < numCh; ++c) {
      dst[c][i] = buf[static_cast<size_t>(c)][idx];
    }
  }

  r.store((ri + n) % cap, std::memory_order_release);
  return n;
}
