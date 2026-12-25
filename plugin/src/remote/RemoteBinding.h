// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

// MixCompare の JmRemote（スマホリモート）製品結線層。
//
// 接続・自動 ON（JmRemote Hub が動いていれば）・利用者の OFF とインスタンス ID の保存・トラック名・
// メーターの送信・Identify は JmRemote の JuceRemoteSession（汎用部品）が持つ。ここは「MixCompare が
// スマホに何を見せるか」（公開パラメータ・コマンド・状態・メーター）だけを決める
// （JmRemote docs/04 の 3 層構造・ADR-08）。MIXCOMPARE_ENABLE_REMOTE=1 のビルドでのみ使う。
//
// スレッド: 生成・破棄・コールバックはメッセージスレッド。saveTo / restoreFrom / setTrackProperties は
//  JuceRemoteSession の規則どおり任意のスレッドから呼べる。

#include <JuceHeader.h>
#include <JuceRemoteSession.h>
#include <memory>
#include <string>
#include <vector>

#include "../core/PlaylistManager.h"

class MixCompare3AudioProcessor;

namespace mc3::remote
{

class RemoteBinding : private MixCompare::PlaylistManager::Listener
{
public:
    /// Processor のコンストラクタの最後（各マネージャを作ったあと）で作る。作るだけでは通信しない
    explicit RemoteBinding(MixCompare3AudioProcessor& processor);
    ~RemoteBinding() override;

    /// 自動接続・ON / OFF・保存と復元・トラック名・Identify はこのセッションに任せる
    jmremote::JuceRemoteSession& session() { return *remoteSession; }
    const jmremote::JuceRemoteSession& session() const { return *remoteSession; }

private:
    // PlaylistManager::Listener（メッセージスレッドで呼ばれる）
    void playlistItemsChanged() override;
    void currentItemChanged(const juce::String& itemId) override;

    jmremote::JuceRemoteSession::Product makeProduct();
    bool handleCommand(const std::string& command, const std::string& argsJson,
                       std::string& outDataJson, std::string& outError);
    void readMeters(std::vector<float>& levels);
    std::string buildStateJson();
    std::string pollStatePatch();
    double currentPositionSec() const;
    bool isHostSyncCapable() const;

    MixCompare3AudioProcessor& processor;
    // 最後に送った再生位置と Sync to Host の可否（変わったときだけ部分更新を送る）
    double lastSentPositionSec = -1.0;
    bool lastSentHostSyncCapable = false;
    // 最後に宣言する（ネットワークスレッドとタイマーを、他のメンバーより先に止める）
    std::unique_ptr<jmremote::JuceRemoteSession> remoteSession;
};

} // namespace mc3::remote
