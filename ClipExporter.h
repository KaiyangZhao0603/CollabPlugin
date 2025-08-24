// ClipExporter.h
#pragma once
#include <string>
#include <vector>
struct ClipExporter {
  // 以当前采样率/通道，录 N 小节（外部在小节起点触发）
  void start(int sampleRate, int channels, int bars, int framesPerBar);
  void push(const float** input, int ch, int n); // 在 processBlock 调用
  bool finishAndWriteWav(std::string tmpPath);   // 写临时 WAV
  std::vector<uint8_t> readAll();                // 读回字节
private:
  int sr=48000,ch=2,remain=0; std::vector<float> buf;
};
