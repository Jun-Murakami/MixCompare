// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#include "RemoteBinding.h"

#include "../ParameterIDs.h"
#include "../PluginProcessor.h"
#include "../core/MeteringService.h"

#include <cmath>

namespace mc3::remote
{

namespace
{
// スマホに見せるパラメータ（この順で一覧に並ぶ）。
// HOST_SYNC_* / METERING_MODE / PLAYLIST_CURRENT_INDEX_NORM などの内部用は出さない
// （選曲は mixcompare.selectTrack コマンドで行う）。
const std::vector<std::string> kExposedParams = {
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
};

// メーターフレームの並び（protocol: plugin.register の meterLayout.levelFields）
//  Peak / RMS は線形ゲイン、Momentary は LKFS。スマホはメーター表示モードに合わせて選んで描く
const std::vector<std::string> kLevelFields = {
    "hostPeakL",     "hostPeakR",     "playlistPeakL",     "playlistPeakR",
    "hostRmsL",      "hostRmsR",      "playlistRmsL",      "playlistRmsR",
    "hostMomentary", "playlistMomentary", "hostMomentaryHold", "playlistMomentaryHold",
};

// 再生位置をスマホへ送る最小の変化量（秒）。再生中はおよそ kStateFlushHz で送られる
constexpr double kPositionEpsilonSec = 0.05;

constexpr int kStateFlushHz = 10;
} // namespace

RemoteBinding::RemoteBinding(MixCompare3AudioProcessor& p, const juce::String& instanceId)
    : processor(p)
{
    jmremote::JuceBridgeOptions options;
    options.exposedParamIds = kExposedParams;
    options.instanceId = instanceId.toStdString();

    const auto format = juce::AudioProcessor::getWrapperTypeDescription(processor.wrapperType);
    bridge = std::make_unique<jmremote::JuceRemoteBridge>(
        processor.getState(), "mixcompare", "MixCompare", JucePlugin_VersionString,
        juce::String(format).toStdString(), std::move(options));

    jmremote::MeterLayout layout;
    layout.levelFields = kLevelFields;
    layout.spectrumBins = 0;
    bridge->setMeterLayout(std::move(layout));

    bridge->setConnectionCallback([this](bool connected, const std::string& text) {
        status.connected = connected;
        status.text = juce::String(text);
        // ハブの再起動などで登録し直したときは、登録時点の状態ではなく今の状態を送り直す
        if (connected)
            stateDirty = true;
    });
    bridge->setCommandHandler([this](const std::string& cmd, const std::string& args,
                                     std::string& data, std::string& err) {
        return handleCommand(cmd, args, data, err);
    });
    bridge->setMeterSubscriptionCallback([this](bool on, uint32_t hz) { setMeterStreaming(on, hz); });

    if (auto* pm = processor.getPlaylistManager())
        pm->addListener(this);
}

RemoteBinding::~RemoteBinding()
{
    stopTimer();
    setMeterStreaming(false, 0);
    if (auto* pm = processor.getPlaylistManager())
        pm->removeListener(this);
    // ブリッジはネットワークスレッドを止めてから破棄される（キュー済みの callAsync は無害化）
    bridge.reset();
}

void RemoteBinding::setEnabled(bool enabled)
{
    status.enabled = enabled;
    if (enabled)
    {
        status.text = "Connecting...";
        bridge->setEnabled(true, buildStateJson());
        startTimerHz(kStateFlushHz);
    }
    else
    {
        stopTimer();
        bridge->setEnabled(false); // 購読中ならメーター停止コールバックも呼ばれる
        status.connected = false;
        status.text = "Off";
    }
}

RemoteStatus RemoteBinding::getStatus() const
{
    return status;
}

bool RemoteBinding::isHubRunning()
{
    jmremote::HubDiscoveryInfo info;
    return jmremote::discoverLocalHub(info);
}

bool RemoteBinding::consumeIdentifyRequest()
{
    return identifyRequested.exchange(false, std::memory_order_acq_rel);
}

juce::String RemoteBinding::getInstanceId() const
{
    return juce::String(bridge->instanceId());
}

void RemoteBinding::setTrackProperties(const juce::AudioProcessor::TrackProperties& props)
{
    bridge->setTrackProperties(props);
}

void RemoteBinding::playlistItemsChanged()
{
    stateDirty = true;
}

void RemoteBinding::currentItemChanged(const juce::String&)
{
    stateDirty = true;
}

void RemoteBinding::timerCallback()
{
    if (!bridge->isConnected())
        return;

    const bool capable = isHostSyncCapable();
    if (capable != lastHostSyncCapable)
    {
        lastHostSyncCapable = capable;
        stateDirty = true;
    }

    const double position = currentPositionSec();
    if (stateDirty)
    {
        stateDirty = false;
        lastSentPositionSec = position;
        bridge->sendStateUpdateJson(buildStateJson());
        return;
    }
    // 再生位置だけの部分更新（再生中は 10Hz、止まっているときはシークしたときだけ）
    if (std::abs(position - lastSentPositionSec) >= kPositionEpsilonSec)
    {
        lastSentPositionSec = position;
        auto* patch = new juce::DynamicObject();
        patch->setProperty("positionSec", position);
        bridge->sendStateUpdateJson(juce::JSON::toString(juce::var(patch), true).toStdString());
    }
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
    const auto args = juce::JSON::parse(juce::String(argsJson));

    if (command == "ui.identify")
    {
        identifyRequested.store(true, std::memory_order_release);
        outDataJson = R"({"identified":true})";
        return true;
    }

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

void RemoteBinding::setMeterStreaming(bool on, uint32_t hz)
{
    if (on && !meterStreaming)
    {
        meterStreaming = true;
        processor.acquireMeterSnapshot(); // エディタと同じスナップショットを読む（減衰を二重に進めない）
    }
    else if (!on && meterStreaming)
    {
        meterStreaming = false;
        meterTimer.stopTimer();
        processor.releaseMeterSnapshot();
        return;
    }
    if (on)
        meterTimer.startTimerHz(static_cast<int>(juce::jlimit<uint32_t>(1, 30, hz)));
}

void RemoteBinding::pushMeters()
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
    const float levels[] = {
        processor.getHostTruePeak(0),     processor.getHostTruePeak(1),
        processor.getPlaylistTruePeak(0), processor.getPlaylistTruePeak(1),
        host.rmsLeft,                     host.rmsRight,
        playlist.rmsLeft,                 playlist.rmsRight,
        host.momentaryLKFS,               playlist.momentaryLKFS,
        host.momentaryHoldLKFS,           playlist.momentaryHoldLKFS,
    };
    bridge->pushLevelMeterSnapshot(levels, std::size(levels));
}

std::string RemoteBinding::buildStateJson() const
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
    auto* root = new juce::DynamicObject();
    root->setProperty("activeTrackId", activeId);
    root->setProperty("durationSec", activeDuration);
    root->setProperty("playlist", playlist);
    root->setProperty("positionSec", currentPositionSec());
    root->setProperty("hostSyncCapable", isHostSyncCapable());
    return juce::JSON::toString(juce::var(root), true).toStdString();
}

} // namespace mc3::remote
