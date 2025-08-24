// GhostPreview.h
#pragma once
#include <vector>
#include <juce_core/juce_core.h>   // 包含 juce::File 定义

struct GhostPreview {
    bool loadFromWavFile(const juce::File& f);
    void mixTo(float** out, int ch, int n, double hostPpq, double hostBpm,
               int startBar, int timeSigNum);
private:
    std::vector<std::vector<float>> data;
    int sr = 48000, channels = 2;
    size_t playPos = 0;
};
