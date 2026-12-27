// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#include "RemoteBinding.h"

#include "../ParameterIDs.h"
#include "../PluginProcessor.h"
#include "../core/MeteringService.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace mc3::remote
{

namespace
{
// スマホに見せるパラメータ（この順で一覧に並ぶ）。
// HOST_SYNC_CAPABLE / PLAYLIST_CURRENT_INDEX_NORM などの内部用は出さない
// （選曲は mixcompare.selectTrack コマンドで行う）。
std::vector<std::string> exposedParams()
{
    return {
        mc3::id::SOURCE_SELECT.getParamID().toStdString(),
        mc3::id::HOST_GAIN.getParamID().toStdString(),
        mc3::id::PLAYLIST_GAIN.getParamID().toStdString(),
        mc3::id::LPF_ENABLED.getParamID().toStdString(),
        mc3::id::LPF_FREQ.getParamID().toStdString(),
        mc3::id::TRANSPORT_PLAYING.getParamID().toStdString(),
        mc3::id::TRANSPORT_LOOP_ENABLED.getParamID().toStdString(),
        mc3::id::TRANSPORT_SEEK_NORM.getParamID().toStdString(),
        mc3::id::LOOP_START_NORM.getParamID().toStdString(),
        mc3::id::LOOP_END_NORM.getParamID().toStdString(),
        // メーター表示モード（Peak / RMS / Momentary）と Sync to Host。スマホのボタンから切り替える
        mc3::id::METERING_MODE.getParamID().toStdString(),
        mc3::id::HOST_SYNC_ENABLED.getParamID().toStdString(),
        mc3::id::BYPASS.getParamID().toStdString(),
    };
}

// メーターフレームの並び（protocol: plugin.register の meterLayout.levelFields）
//  Peak / RMS は線形ゲイン、Momentary は LKFS。スマホはメーター表示モードに合わせて選んで描く
std::vector<std::string> levelFields()
{
    return {
        "hostPeakL",     "hostPeakR",         "playlistPeakL",     "playlistPeakR",
        "hostRmsL",      "hostRmsR",          "playlistRmsL",      "playlistRmsR",
        "hostMomentary", "playlistMomentary", "hostMomentaryHold", "playlistMomentaryHold",
    };
}

// 再生位置をスマホへ送る最小の変化量（秒）。再生中はセッションのタイマー（10Hz）ごとに送られる
constexpr double kPositionEpsilonSec = 0.05;
} // namespace

RemoteBinding::RemoteBinding(MixCompare3AudioProcessor& p)
    : processor(p)
{
    remoteSession = std::make_unique<jmremote::JuceRemoteSession>(processor, processor.getState(), makeProduct());
    if (auto* pm = processor.getPlaylistManager())
        pm->addListener(this);
}

RemoteBinding::~RemoteBinding()
{
    // 先にセッションを止める（ネットワークスレッド停止・メータースナップショットの解放）
    remoteSession.reset();
    if (auto* pm = processor.getPlaylistManager())
        pm->removeListener(this);
}

jmremote::JuceRemoteSession::Product RemoteBinding::makeProduct()
{
    jmremote::JuceRemoteSession::Product product;
    product.pluginType = "mixcompare";
    product.pluginName = "MixCompare";
    product.pluginVersion = JucePlugin_VersionString;
    product.exposedParamIds = exposedParams();
    product.meterLayout.levelFields = levelFields();
    product.meterLayout.spectrumBins = 0;
    product.readMeters = [this](std::vector<float>& levels) { readMeters(levels); };
    // メーターを送っている間だけ、Editor と同じ共有スナップショットを動かす（減衰を二重に進めない）
    product.onMeterSubscription = [this](bool streaming) {
        if (streaming)
            processor.acquireMeterSnapshot();
        else
            processor.releaseMeterSnapshot();
    };
    product.buildStateJson = [this] { return buildStateJson(); };
    product.pollStatePatch = [this] { return pollStatePatch(); };
    product.commandHandler = [this](const std::string& cmd, const std::string& args, std::string& data,
                                    std::string& err) { return handleCommand(cmd, args, data, err); };
    return product;
}

void RemoteBinding::playlistItemsChanged()
{
    remoteSession->markStateDirty();
}

void RemoteBinding::currentItemChanged(const juce::String&)
{
    remoteSession->markStateDirty();
}

double RemoteBinding::currentPositionSec() const
{
    if (auto* tm = processor.getTransportManager())
        return juce::jmax(0.0, tm->getPosition());
    return 0.0;
}

bool RemoteBinding::isHostSyncCapable() const
{
    if (auto* v = processor.getState().getRawParameterValue(mc3::id::HOST_SYNC_CAPABLE.getParamID()))
        return v->load(std::memory_order_relaxed) >= 0.5f;
    return false;
}

bool RemoteBinding::handleCommand(const std::string& command, const std::string& argsJson,
                                  std::string& outDataJson, std::string& outError)
{
    // ui.identify は JuceRemoteSession が処理する（Editor が consumeIdentifyRequest で枠を点滅）
    const auto args = juce::JSON::parse(juce::String(argsJson));

    if (command == "mixcompare.meteringReset")
    {
        // "momentary" / "peak"、省略時は両方（protocol: MixCompareMeteringResetArgs）
        processor.resetMetering(args.getProperty("type", juce::var()).toString());
        outDataJson = R"({"reset":true})";
        return true;
    }

    if (command == "mixcompare.seek")
    {
        // 秒指定のシーク。同じ位置でも毎回シークする（protocol: MixCompareSeekArgs）
        const auto pos = args.getProperty("positionSec", juce::var());
        if (!pos.isDouble() && !pos.isInt() && !pos.isInt64())
        {
            outError = "INVALID_PAYLOAD";
            return false;
        }
        const bool seeked = processor.requestSeek(static_cast<double>(pos));
        outDataJson = seeked ? R"({"seeked":true})" : R"({"seeked":false})";
        return true;
    }

    if (command == "mixcompare.selectTrack")
    {
        const auto trackId = args.getProperty("trackId", juce::var()).toString();
        if (auto* pm = processor.getPlaylistManager(); pm != nullptr && trackId.isNotEmpty())
        {
            const auto items = pm->getAllItems();
            for (int i = 0; i < items.size(); ++i)
            {
                if (items.getReference(i).id == trackId)
                {
                    processor.selectPlaylistItem(i);
                    outDataJson = R"({"selected":true})";
                    return true;
                }
            }
        }
        outError = "INVALID_PAYLOAD";
        return false;
    }

    outError = "COMMAND_FORBIDDEN";
    return false;
}

void RemoteBinding::readMeters(std::vector<float>& levels)
{
    // True Peak は Processor の共有スナップショット（読んでも減衰が進まない）。RMS と Momentary は
    //  MeteringService の読み取り専用の値（Editor の meterUpdate と同じ出どころ）
    using Source = MixCompare::MeteringService::MeterSource;
    MixCompare::MeteringService::MeterValues host, playlist;
    if (auto* ms = processor.getMeteringService())
    {
        host = ms->getMeterValues(Source::Host);
        playlist = ms->getMeterValues(Source::Playlist);
    }
    const float values[] = {
        processor.getHostTruePeak(0),     processor.getHostTruePeak(1),
        processor.getPlaylistTruePeak(0), processor.getPlaylistTruePeak(1),
        host.rmsLeft,                     host.rmsRight,
        playlist.rmsLeft,                 playlist.rmsRight,
        host.momentaryLKFS,               playlist.momentaryLKFS,
        host.momentaryHoldLKFS,           playlist.momentaryHoldLKFS,
    };
    std::copy_n(values, std::min(levels.size(), std::size(values)), levels.begin());
}

std::string RemoteBinding::buildStateJson()
{
    // protocol: MixCompareState。ファイルのフルパスは絶対に含めない（ID・表示名・長さのみ）。
    juce::Array<juce::var> playlist;
    juce::String activeId;
    double activeDuration = 0.0;
    if (auto* pm = processor.getPlaylistManager())
    {
        const auto items = pm->getAllItems();
        const int current = pm->getCurrentIndex();
        for (int i = 0; i < items.size(); ++i)
        {
            const auto& item = items.getReference(i);
            auto* obj = new juce::DynamicObject();
            obj->setProperty("id", item.id);
            obj->setProperty("title", item.displayName);
            obj->setProperty("durationSec", juce::jmax(0.0, item.duration));
            playlist.add(juce::var(obj));
            if (i == current)
            {
                activeId = item.id;
                activeDuration = juce::jmax(0.0, item.duration);
            }
        }
    }
    // 全体の状態にも再生位置と Sync to Host の可否が載るので、部分更新の基準もここで揃える
    lastSentPositionSec = currentPositionSec();
    lastSentHostSyncCapable = isHostSyncCapable();

    auto* root = new juce::DynamicObject();
    root->setProperty("activeTrackId", activeId);
    root->setProperty("durationSec", activeDuration);
    root->setProperty("playlist", playlist);
    root->setProperty("positionSec", lastSentPositionSec);
    root->setProperty("hostSyncCapable", lastSentHostSyncCapable);
    return juce::JSON::toString(juce::var(root), true).toStdString();
}

std::string RemoteBinding::pollStatePatch()
{
    // 再生位置（再生中は 10Hz、止まっているときはシークしたときだけ）と、Sync to Host の可否が
    //  変わったときだけの部分更新
    auto* patch = new juce::DynamicObject();
    const juce::var holder(patch);
    const double position = currentPositionSec();
    if (std::abs(position - lastSentPositionSec) >= kPositionEpsilonSec)
    {
        lastSentPositionSec = position;
        patch->setProperty("positionSec", position);
    }
    const bool capable = isHostSyncCapable();
    if (capable != lastSentHostSyncCapable)
    {
        lastSentHostSyncCapable = capable;
        patch->setProperty("hostSyncCapable", capable);
    }
    if (patch->getProperties().isEmpty())
        return {};
    return juce::JSON::toString(holder, true).toStdString();
}

} // namespace mc3::remote
