// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
// Web デモの DSP（wasm/src、JUCE を使わない移植）がプラグインと同じ音を出すこと。
#include "TestKit.h"
#include "ParameterIDs.h"
#include "core/FormatUtils.h"
#include "dsp_engine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace testkit;

TEST_CASE("The web demo sounds like the plugin", "[web-demo]")
{
    const double sampleRate = 48000.0;
    const int numSamples = 48000;
    const auto input = noise(0.0, numSamples);

    for (int seed = 1; seed <= 12; ++seed)
    {
        const auto processor = makeProcessor();
        mc_wasm::DspEngine demo;
        demo.prepare(sampleRate, 128);

        juce::Random random(seed);
        const float gainDb = random.nextFloat() * -30.0f;
        const float hz = static_cast<float>(mc3::format::quantizeFrequencyForProcessing(100.0 + random.nextFloat() * 15000.0));
        const bool lpf = seed % 3 != 0;
        setParameter(*processor, mc3::id::SOURCE_SELECT.getParamID(), 0.0f);
        setParameter(*processor, mc3::id::HOST_GAIN.getParamID(), gainDb);
        setParameter(*processor, mc3::id::LPF_ENABLED.getParamID(), lpf ? 1.0f : 0.0f);
        setParameter(*processor, mc3::id::LPF_FREQ.getParamID(), hz);
        demo.setSourceSelect(0);
        demo.setHostGainDb(getParameter(*processor, mc3::id::HOST_GAIN.getParamID()));
        demo.setLpfEnabled(lpf);
        demo.setLpfFrequency(static_cast<float>(mc3::format::quantizeFrequencyForProcessing(getParameter(*processor, mc3::id::LPF_FREQ.getParamID()))));

        demo.loadHostTrack(input.getReadPointer(0), input.getReadPointer(1), numSamples, sampleRate);
        demo.hostSetPlaying(true);
        Buffer fromDemo(2, numSamples);
        for (int start = 0; start < numSamples; start += 128)
            demo.processBlock(fromDemo.getWritePointer(0, start), fromDemo.getWritePointer(1, start),
                              std::min(128, numSamples - start));
        auto fromPlugin = prepareAndRender(*processor, input, sampleRate);
        // 始まりの状態（どちらのソースを選んでいるか）は違うので、切り替えの補間が終わってから比べる
        fromDemo.clear(0, 4800);
        fromPlugin.clear(0, 4800);

        INFO("seed " << seed << ", " << gainDb << " dB, LPF " << (lpf ? hz : 0.0f));
        CHECK(maxDifference(fromPlugin, fromDemo) < 1.0e-4);
    }
}
