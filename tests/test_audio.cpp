// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
// 信号の通り道: ゲイン、ソースの切り替え、LPF、再生、メーター。
#include "MixCompareKit.h"
#include "audio/InMemoryPlaybackSource.h"
#include "audio/MomentaryProcessor.h"
#include "core/AudioEngine.h"
#include "core/FormatUtils.h"
#include "core/MeteringService.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>

using namespace testkit;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr double kRate = 48000.0;

std::unique_ptr<juce::AudioProcessor> makeHostListening()
{
    auto p = makeProcessor();
    setParameter(*p, mc3::id::SOURCE_SELECT.getParamID(), 0.0f);
    return p;
}

// 2 秒の曲を再生するエンジン。1 ブロックずつ進める
struct Player
{
    Player()
    {
        engine.prepareToPlay(kRate, 512);
        params.currentSourceIndex = 1;
        params.transportPlaying = true;
        engine.setPlaybackSource(std::make_shared<MixCompare::InMemoryPlaybackSource>(ramp(), kRate));
        engine.onPlaybackStopped = [this] { ++stops; };
    }

    // サンプルの値が位置を表す曲（0 → 0.96）
    static Buffer ramp()
    {
        Buffer b(2, 96000);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample(ch, i, static_cast<float>(i) * 1.0e-5f);
        return b;
    }

    Buffer play(int numBlocks)
    {
        Buffer all(2, numBlocks * 512);
        juce::MidiBuffer midi;
        for (int b = 0; b < numBlocks; ++b)
        {
            auto block = silence(512);
            engine.setRealtimeParams(params);
            engine.processBlock(block, midi);
            for (int ch = 0; ch < 2; ++ch)
                all.copyFrom(ch, b * 512, block, ch, 0, 512);
        }
        return all;
    }

    MixCompare::AudioEngine engine;
    MixCompare::AudioEngine::RealtimeParams params;
    int stops = 0;
};
} // namespace

TEST_CASE("Host side at 0 dB passes the DAW's sound untouched", "[audio]")
{
    const auto processor = makeHostListening();
    const auto input = noise(-1.0, 48000);
    const auto output = prepareAndRender(*processor, input, kRate);
    // ソースの切り替えは 3 ms で補間される
    Buffer in(2, 47000), out(2, 47000);
    for (int ch = 0; ch < 2; ++ch)
    {
        in.copyFrom(ch, 0, input, ch, 1000, 47000);
        out.copyFrom(ch, 0, output, ch, 1000, 47000);
    }
    CHECK(identical(in, out));
}

TEST_CASE("Host gain changes the host side only", "[audio]")
{
    const auto processor = makeHostListening();
    setParameter(*processor, mc3::id::HOST_GAIN.getParamID(), -12.0f);
    setParameter(*processor, mc3::id::PLAYLIST_GAIN.getParamID(), -40.0f);
    const auto output = prepareAndRender(*processor, sine(kRate, 1000.0, -6.0, 48000), kRate);
    CHECK_THAT(toneDb(output, 0, kRate, 1000.0, 24000, 24000), WithinAbs(-18.0, 0.02));
}

TEST_CASE("Playlist side without a track is silent", "[audio]")
{
    const auto processor = makeProcessor();
    setParameter(*processor, mc3::id::SOURCE_SELECT.getParamID(), 1.0f);
    const auto output = prepareAndRender(*processor, noise(0.0, 48000), kRate);
    CHECK(output.getMagnitude(1000, 47000) == 0.0f);
}

TEST_CASE("The low-pass filter falls 24 dB per octave from its cutoff, as its name says", "[audio]")
{
    const auto processor = makeHostListening();
    setParameter(*processor, mc3::id::LPF_ENABLED.getParamID(), 1.0f);
    setParameter(*processor, mc3::id::LPF_FREQ.getParamID(), 1000.0f);
    const auto levelAt = [&](double hz)
    {
        return toneDb(prepareAndRender(*processor, sine(kRate, hz, 0.0, 48000), kRate), 0, kRate, hz, 24000, 24000);
    };
    CHECK_THAT(levelAt(100.0), WithinAbs(0.0, 0.05));
    CHECK_THAT(levelAt(1000.0), WithinAbs(-3.01, 0.1));
    CHECK_THAT(levelAt(2000.0), WithinAbs(-24.3, 0.3));
    CHECK_THAT(levelAt(4000.0), WithinAbs(-48.9, 0.3));
}

TEST_CASE("The filter frequency is what the screen shows", "[audio]")
{
    using namespace mc3::format;
    CHECK(quantizeFrequencyForProcessing(999.9) == 999.0);
    CHECK(quantizeFrequencyForProcessing(1000.0) == 1000.0);
    CHECK_THAT(quantizeFrequencyForProcessing(12045.0), WithinAbs(12000.0, 1.0e-6));
    CHECK(quantizeFrequencyForProcessing(-1.0) == 0.0);
    CHECK(frequencyHumanReadable(999.9) == "999 Hz");
    CHECK(frequencyHumanReadable(1000.0) == "1.0 kHz");
    CHECK(frequencyHumanReadable(12045.0) == "12.0 kHz");
}

TEST_CASE("Playback: plays from the start and stops once at the end", "[audio][playback]")
{
    Player player;
    const auto played = player.play(4);
    CHECK_THAT(played.getSample(0, 1500), WithinAbs(1500 * 1.0e-5, 1.0e-6));
    CHECK(player.stops == 0);

    player.play(200);
    CHECK(player.stops == 1);
    CHECK(player.play(1).getMagnitude(0, 512) == 0.0f);
}

// 停止中に曲を読み込むと（DAW の起動時など）、曲の頭の約 10 ms が鳴っていた
TEST_CASE("Changing the track while stopped makes no sound", "[audio][playback]")
{
    Player player;
    player.params.transportPlaying = false;
    player.play(1);
    player.engine.setPlaybackSource(std::make_shared<MixCompare::InMemoryPlaybackSource>(constant(0.5f, 96000), kRate));
    CHECK(player.play(8).getMagnitude(0, 8 * 512) == 0.0f);

    // 再生を始めると、新しい曲が頭から、欠けずに鳴る
    player.params.transportPlaying = true;
    const auto played = player.play(4);
    CHECK_THAT(played.findMinMax(0, 0, played.getNumSamples()).getStart(), WithinAbs(0.5, 1.0e-6));
}

TEST_CASE("Changing the track while playing crossfades without a gap", "[audio][playback]")
{
    const auto track = [] { return std::make_shared<MixCompare::InMemoryPlaybackSource>(constant(0.5f, 96000), kRate); };
    Player player;
    player.play(1);
    player.engine.setPlaybackSource(track());
    player.play(4);
    player.engine.setPlaybackSource(track());
    const auto played = player.play(4);
    CHECK(played.findMinMax(0, 0, played.getNumSamples()).getStart() > 0.35f);
    CHECK(played.getMagnitude(0, played.getNumSamples()) <= 0.5f + 1.0e-6f);
}

TEST_CASE("Playback: seeking jumps to the position", "[audio][playback]")
{
    Player player;
    player.play(2);
    player.engine.seekSeconds(1.0);
    // シークの直後は短いフェードインが付く
    CHECK_THAT(player.play(2).getSample(0, 1000), WithinAbs((48000 + 1000) * 1.0e-5, 2.0e-5));
}

TEST_CASE("Playback: a loop stays inside its range", "[audio][playback]")
{
    Player player;
    player.params.loopEnabled = true;
    player.params.loopStartSamples = 24000.0;
    player.params.loopEndSamples = 48000.0;
    player.engine.seekSeconds(0.5);
    const auto played = player.play(400);
    CHECK(player.stops == 0);
    float lowest = 1.0f;
    for (int i = 2000; i < played.getNumSamples(); ++i)
        lowest = std::min(lowest, played.getSample(0, i));
    CHECK(played.getMagnitude(0, played.getNumSamples()) <= 48000 * 1.0e-5f + 1.0e-6f);
    // 折り返しのつなぎ目は 10 ms でフェードするので、下限は少しだけ下回る
    CHECK(lowest >= 0.0f);
    CHECK(played.getMagnitude(played.getNumSamples() - 24000, 24000) > 0.4f);
}

TEST_CASE("Playback: a file with another sample rate keeps its pitch", "[audio][playback]")
{
    Player player;
    player.engine.setPlaybackSource(std::make_shared<MixCompare::InMemoryPlaybackSource>(sine(96000.0, 1000.0, -6.0, 192000), 96000.0));
    const auto played = player.play(120);
    CHECK_THAT(toneDb(played, 0, kRate, 1000.0, 12000, 48000), WithinAbs(-6.0, 0.05));
}

TEST_CASE("Playback in sync with the DAW follows its position", "[audio][playback]")
{
    Player player;
    for (int b = 0; b < 40; ++b)
    {
        // DAW は 0.5 秒の位置から再生している
        player.engine.setHostSyncState(true, true, 0.5 + b * 512.0 / kRate);
        const auto block = player.play(1);
        if (b > 2)
            CHECK_THAT(block.getSample(0, 0), WithinAbs((24000 + b * 512) * 1.0e-5, 0.02 * kRate * 1.0e-5 + 1.0e-4));
    }
    player.engine.setHostSyncState(true, false, 1.0);
    CHECK(player.play(1).getMagnitude(0, 512) == 0.0f);
}

TEST_CASE("Meters: each source shows its own level", "[audio][meters]")
{
    using Source = MixCompare::MeteringService::MeterSource;
    const auto processor = makeHostListening();
    setParameter(*processor, mc3::id::HOST_GAIN.getParamID(), -6.0f);
    prepareAndRender(*processor, sine(kRate, 997.0, -10.0, 96000), kRate);
    const auto* meters = mixCompare(*processor).getMeteringService();
    CHECK_THAT(gainToDb(meters->getMeterValues(Source::Host).peakLeft), WithinAbs(-16.0, 0.1));
    CHECK_THAT(gainToDb(meters->getMeterValues(Source::Host).rmsLeft), WithinAbs(-19.01, 0.2));
    CHECK_THAT(meters->getMeterValues(Source::Host).momentaryLKFS, WithinAbs(-16.0, 0.1));
    CHECK(meters->getMeterValues(Source::Playlist).peakLeft == 0.0f);
    CHECK_THAT(gainToDb(meters->getMeterValues(Source::Output).peakLeft), WithinAbs(-16.0, 0.1));
}

// ホストは約束した長さより短いブロックも渡してくる（FL Studio など）。
//  そのとき A 側のメーターが出力のメーターと違う値を示してはいけない
TEST_CASE("Meters read the same with short blocks", "[audio][meters]")
{
    using Source = MixCompare::MeteringService::MeterSource;
    const auto processor = makeHostListening();
    processor->setRateAndBufferSizeDetails(kRate, 512);
    processor->prepareToPlay(kRate, 512);
    // 後半だけ鳴る音。短いブロックで古いサンプルが混ざると、値がずれる
    auto input = sine(kRate, 997.0, -10.0, 96000);
    input.clear(0, 90000);
    render(*processor, input, 100);
    const auto* meters = mixCompare(*processor).getMeteringService();
    CHECK_THAT(meters->getMeterValues(Source::Host).momentaryLKFS,
               WithinAbs(meters->getMeterValues(Source::Output).momentaryLKFS, 0.05));
}

// ITU-R BS.1770: 997 Hz・両チャンネル同じ正弦波なら、ピークの dBFS がそのまま LKFS になる
TEST_CASE("Momentary loudness follows a loud passage back down", "[meters]")
{
    MixCompare::MomentaryProcessor meter;
    meter.prepareToPlay(kRate, 512);
    const auto feed = [&](const Buffer& input)
    {
        for (int start = 0; start + 512 <= input.getNumSamples(); start += 512)
        {
            Buffer block(2, 512);
            for (int ch = 0; ch < 2; ++ch)
                block.copyFrom(ch, 0, input, ch, start, 512);
            meter.processBlock(block);
        }
        return meter.getMomentaryLKFS();
    };
    CHECK_THAT(feed(sine(kRate, 997.0, 0.0, 48000 * 20)), WithinAbs(0.0, 0.1));
    CHECK_THAT(feed(sine(kRate, 997.0, -50.0, 48000)), WithinAbs(-50.0, 0.1));
}
