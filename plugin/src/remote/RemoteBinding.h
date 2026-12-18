// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

// MixCompare の JmRemote（スマホリモート）製品結線層。
//
// JmRemote 側（jmremote-client / JUCE アダプタ）は製品を知らない汎用部品で、
// 「どのパラメータ・コマンド・状態をスマホに見せるか」はここだけで決める
// （JmRemote docs/04 §1 の 3 層構造・ADR-08）。MIXCOMPARE_ENABLE_REMOTE=1 のビルドでのみ使う。
//
// スレッド: すべてメッセージスレッドから使う（コールバックもアダプタがメッセージスレッドへ渡す）。

#include <JuceHeader.h>
#include <JuceRemoteBridge.h>
#include <atomic>
#include <iterator>
#include <memory>

#include "../core/PlaylistManager.h"

class MixCompare3AudioProcessor;

namespace mc3::remote
{

/// エディタ（WebUI）に見せる状態
struct RemoteStatus
{
    bool enabled = false;
    bool connected = false;
    juce::String text = "Off";
};

class RemoteBinding : private MixCompare::PlaylistManager::Listener,
                      private juce::Timer
{
public:
    /// instanceId: プラグイン状態に保存してある ID（空なら新規発行）
    RemoteBinding(MixCompare3AudioProcessor& processor, const juce::String& instanceId);
    ~RemoteBinding() override;

    void setEnabled(bool enabled);
    RemoteStatus getStatus() const;

    /// JmRemote Hub が動いているか（ユーザー専用の hub.json があるか）。ファイルを読むだけ
    static bool isHubRunning();

    /// スマホの "Identify" 要求（エディタが枠を点滅させたら消費する）
    bool consumeIdentifyRequest();

    /// プラグイン状態に保存する ID（再読込後も同じインスタンスとしてスマホに見せる）
    juce::String getInstanceId() const;

    /// DAW のトラック名・色をスマホ一覧に出す（メッセージスレッド）
    void setTrackProperties(const juce::AudioProcessor::TrackProperties& props);

private:
    // PlaylistManager::Listener（メッセージスレッドで呼ばれる）
    void playlistItemsChanged() override;
    void currentItemChanged(const juce::String& itemId) override;

    // juce::Timer: プレイリスト状態の送信（変更をまとめて 10Hz 以下で送る）
    void timerCallback() override;

    bool handleCommand(const std::string& command, const std::string& argsJson,
                       std::string& outDataJson, std::string& outError);
    void setMeterStreaming(bool on, uint32_t hz);
    void pushMeters();
    std::string buildStateJson() const;
    double currentPositionSec() const;
    bool isHostSyncCapable() const;

    MixCompare3AudioProcessor& processor;
    std::unique_ptr<jmremote::JuceRemoteBridge> bridge;

    RemoteStatus status;
    std::atomic<bool> identifyRequested{false};
    bool stateDirty = false;
    double lastSentPositionSec = -1.0;
    bool lastHostSyncCapable = false;

    bool meterStreaming = false;
    juce::TimedCallback meterTimer{[this] { pushMeters(); }};
};

} // namespace mc3::remote
