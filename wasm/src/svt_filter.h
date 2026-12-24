// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <cmath>

namespace mc_wasm
{

/// Vadim Zavalishin の Topology-Preserving Transform (TPT) State Variable Filter
/// juce::dsp::StateVariableTPTFilter 互換のローパスフィルタ
class StateVariableTPTFilter
{
public:
    void prepare(double sampleRate)
    {
        this->sampleRate = sampleRate;
        updateCoefficients();
        reset();
    }

    void reset()
    {
        s1 = 0.0f;
        s2 = 0.0f;
    }

    void setCutoffFrequency(float freqHz)
    {
        if (std::abs(freqHz - cutoffFreq) < 0.01f)
            return;
        cutoffFreq = freqHz;
        updateCoefficients();
    }

    void setResonance(float q)
    {
        oneOverQ = 1.0f / q;
        updateCoefficients();
    }

    /// ローパス出力を返す
    float processSample(float input)
    {
        // TPT SVF: g = tan(pi * fc / fs)
        // v1 = (input - 2*s2 - s1 * (1 + g)) * 1 / (1 + g*(g + 1/Q))
        const float hp = (input - (oneOverQ + g) * s1 - s2) * h;
        const float bp = g * hp + s1;
        const float lp = g * bp + s2;

        s1 = g * hp + bp;
        s2 = g * bp + lp;

        return lp;
    }

private:
    void updateCoefficients()
    {
        g = static_cast<float>(std::tan(M_PI * static_cast<double>(cutoffFreq) / sampleRate));
        h = 1.0f / (1.0f + oneOverQ * g + g * g);
    }

    double sampleRate = 44100.0;
    float cutoffFreq = 20000.0f;
    float g = 0.0f;
    float oneOverQ = 1.4142135623730951f;  // Q = 1/sqrt(2)（setResonance するまで）
    float h = 0.0f;

    // フィルタ状態
    float s1 = 0.0f;
    float s2 = 0.0f;
};

/// 24 dB/oct のローパス: 2 次を 2 段（4 次バターワース）。AudioEngine の lowPassStages と同じ
class LowPassFilter24
{
public:
    LowPassFilter24()
    {
        stages[0].setResonance(0.5411961f);
        stages[1].setResonance(1.3065630f);
    }

    void prepare(double sampleRate) { for (auto& stage : stages) stage.prepare(sampleRate); }
    void reset() { for (auto& stage : stages) stage.reset(); }
    void setCutoffFrequency(float freqHz) { for (auto& stage : stages) stage.setCutoffFrequency(freqHz); }
    float processSample(float input) { return stages[1].processSample(stages[0].processSample(input)); }

private:
    StateVariableTPTFilter stages[2];
};

} // namespace mc_wasm
