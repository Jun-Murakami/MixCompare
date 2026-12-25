// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "core/ErrorManager.h"
#include "util/WebViewStartupMonitor.h"
#include <optional>
#include <vector>

class MixCompare3AudioProcessorEditor : public juce::AudioProcessorEditor,
                                       public MixCompare::StateManager::Listener,
                                       public MixCompare::TransportManager::Listener,
                                       public MixCompare::PlaylistManager::Listener,
                                       public juce::FileDragAndDropTarget,
                                       private juce::Timer
{
public:
    // 基底クラスの transportStateChanged を両方とも明示的に導入
    // （StateManager::Listener と TransportManager::Listener の両方で定義されているため）
    using MixCompare::StateManager::Listener::transportStateChanged;
    using MixCompare::TransportManager::Listener::transportStateChanged;

    explicit MixCompare3AudioProcessorEditor(MixCompare3AudioProcessor&);
    ~MixCompare3AudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void setScaleFactor(float newScale) override;

    // 音声ファイルのドラッグ＆ドロップ（複数可）。ページではなくこのエディターが受け取る。
    //  ページが受け取るとファイルの場所が分からず、プレイリストに保存できないため。
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    // プレイリスト更新をWebUIに送信
    void sendPlaylistUpdate();
    void sendTransportStateUpdate();

    void sendTransportPositionUpdate(double positionInSeconds);
    void sendTrackChangeUpdate(); // Combined update for track switching
    void sendMeteringReset(); // Send metering reset notification to WebUI
    void sendFileDragState(bool isOver); // 点線の枠の表示を切り替える
    
    // エラー通知をWebUIに送信
    void sendErrorNotification(const MixCompare::ErrorInfo& error);

    // メータリングモードの更新通知（PluginProcessorから呼ばれる）
    void updateMeteringModeCache();

private:
    void timerCallback() override;
    // StateManager / Managers のリスナー実装（UI送信の一元化）
    void stateChanged(const juce::ValueTree& newState) override;
    void playlistChanged() override;
    void transportStateChanged(MixCompare::TransportManager::TransportState newState) override;
    void transportPositionChanged(double newPosition) override;
    void loopStateChanged(bool enabled, double start, double end) override;
    void currentItemChanged(const juce::String& itemId) override;
    
    // リソースプロバイダ
    using Resource = juce::WebBrowserComponent::Resource;
    std::optional<Resource> getResource(const juce::String& url) const;
    
    // ネイティブ関数ハンドラ
    void handlePlaylistAction(const juce::Array<juce::var>& args,
                              juce::WebBrowserComponent::NativeFunctionCompletion completion);
    void handleWindowAction(const juce::Array<juce::var>& args,
                            juce::WebBrowserComponent::NativeFunctionCompletion completion);
    void handleSystemAction(const juce::Array<juce::var>& args,
                           juce::WebBrowserComponent::NativeFunctionCompletion completion);
    
    // 初期パラメータ送信
    void sendInitialParameters();
                           
    
    // JUCE の AudioProcessorEditor::processor と名前が衝突しないように、
    // 型付き参照は audioProcessor という名前で保持する
    MixCompare3AudioProcessor& audioProcessor;
    
    // Webパラメータリレー（WebBrowserComponentより先に宣言）
    juce::WebSliderRelay webHostGainRelay;
    juce::WebSliderRelay webPlaylistGainRelay;
    juce::WebSliderRelay webLpfFreqRelay;
    juce::WebToggleButtonRelay webLpfEnabledRelay;
    juce::WebComboBoxRelay webSourceSelectRelay;
    juce::WebComboBoxRelay webMeteringModeRelay;
    juce::WebToggleButtonRelay webTransportPlayingRelay;
    juce::WebToggleButtonRelay webLoopEnabledRelay;
    juce::WebSliderRelay webTransportSeekNormRelay;
    juce::WebSliderRelay webLoopStartNormRelay;
    juce::WebSliderRelay webLoopEndNormRelay;
    juce::WebSliderRelay webPlaylistCurrentIndexNormRelay;
    juce::WebToggleButtonRelay webHostSyncEnabledRelay;
    juce::WebToggleButtonRelay webHostSyncCapableRelay;
    
    // パラメータアタッチメント
    juce::WebSliderParameterAttachment hostGainAttachment;
    juce::WebSliderParameterAttachment playlistGainAttachment;
    juce::WebSliderParameterAttachment lpfFreqAttachment;
    juce::WebToggleButtonParameterAttachment lpfEnabledAttachment;
    juce::WebComboBoxParameterAttachment sourceSelectAttachment;
    juce::WebComboBoxParameterAttachment meteringModeAttachment;
    juce::WebToggleButtonParameterAttachment transportPlayingAttachment;
    juce::WebToggleButtonParameterAttachment loopEnabledAttachment;
    juce::WebSliderParameterAttachment transportSeekNormAttachment;
    juce::WebSliderParameterAttachment loopStartNormAttachment;
    juce::WebSliderParameterAttachment loopEndNormAttachment;
    juce::WebSliderParameterAttachment playlistCurrentIndexNormAttachment;
    juce::WebToggleButtonParameterAttachment hostSyncEnabledAttachment;
    juce::WebToggleButtonParameterAttachment hostSyncCapableAttachment;

    // WebViewPluginDemo 準拠: DOM要素にパラメータインデックスを注入して自動バインド
    juce::WebControlParameterIndexReceiver controlParameterIndexReceiver;
    
    // WebView ライフタイム監視（構築/破棄の時点を把握して安全に停止・破棄するため）
    struct WebViewLifetimeGuard : public juce::WebViewLifetimeListener
    {
        std::atomic<bool> constructed{ false };
        void webViewConstructed(juce::WebBrowserComponent*) override { constructed.store(true, std::memory_order_release); }
        void webViewDestructed(juce::WebBrowserComponent*) override { constructed.store(false, std::memory_order_release); }
        bool isConstructed() const { return constructed.load(std::memory_order_acquire); }
    } webViewLifetimeGuard;
    
    // WebView関連（最後に宣言）
    // UI が出ないときに原因と対処を表示する。webView の破棄中にも getResource() から使うので手前に置く。
    std::unique_ptr<wvdiag::WebViewStartupMonitor> startupMonitor;

    juce::WebBrowserComponent webView;
    
    // デバッグモード
    bool useLocalDevServer = false;
    
    // シーケンス番号（トランスポート更新の競合防止用）
    std::atomic<int> transportSequenceNumber{0};
    int lastSentSequenceNumber = 0;

    // セッションID（Editor再生成時など、古いシーケンスを無効化するための世代識別子）
    std::atomic<uint64_t> transportSessionId{0};
    static std::atomic<uint64_t> transportSessionIdGenerator;

    // 更新リビジョン（遅延着信の古い更新を破棄するための単調増加番号）
    //  - playlistRevision: プレイリストの並べ替え/追加/削除/選択などの変更ごとに++
    //  - transportRevision: 再生/一時停止/停止/シーク/ループ設定変更などの変更ごとに++
    std::atomic<uint64_t> playlistRevision{0};
    std::atomic<uint64_t> transportRevision{0};
    
    // トランスポート状態のキャッシュ（変更検出用）
    bool lastTransportIsPlaying{false};
    [[maybe_unused]] double lastTransportPosition{0.0}; // 現在未使用。将来的な位置変化検出のために保持し、未使用警告のみ抑止
    bool lastTransportLoopEnabled{false};

    // メータリングモードのキャッシュ（変更検出用）
    int cachedMeteringMode{0};

    // スマホリモート（JmRemote）の表示
    static juce::var remoteInfoToVar(const MixCompare3AudioProcessor::RemoteInfo& info);
    void updateRemoteUi();
    MixCompare3AudioProcessor::RemoteInfo lastRemoteInfo;
    int remoteStatusTick{0};
    // WebUI が Remote の状態を一度でも問い合わせたら true（それまでは Identify の点滅を取っておく。
    //  Identify で DAW がこの画面を開いた直後は、まだページの読み込み中で合図が届かないため）
    bool remoteUiReady { false };

    // リサイズグリッパー（スタンドアロン用）
    std::unique_ptr<juce::ResizableCornerComponent> resizer;
    juce::ComponentBoundsConstrainer resizerConstraints;

    // WebUI リサイズハンドル用：CSS px → 論理 px の換算比率。
    //  ドラッグ開始時（サイズが安定している瞬間）に getWidth()/innerWidth で 1 回だけ確定し、
    //  ドラッグ中は固定する。毎フレーム再計算すると WebView の innerWidth 反映遅延で比率が
    //  発散する（巨大化）/最小に貼り付く ため、必ず開始時固定とする。
    double webResizeRatioW { 1.0 };
    double webResizeRatioH { 1.0 };
    // WebUI が apply_layout で報告する devicePixelRatio（真のディスプレイ倍率）。
    //  applyDisplayScale が Linux 埋め込み時のウィンドウ物理サイズ補正(transform)に使う。
    double lastWebViewDpr { -1.0 };
    // APVTS state の保存サイズ（editorWidth/editorHeight）から復元したか。
    //  復元した場合、apply_layout の初回リサイズで保存値（論理px）を上書きしない（毎回リセットされるバグの修正）。
    bool   restoredFromSavedSize { false };

    // --- リサイズの「真のバックプレッシャ」用 ---
    //  resizeTo は setSize 後すぐに completion を返さず、ホストが実際にウィンドウを
    //  リサイズし終えた（guiSetSize/onSize の echo で resized() が再発火した）ことを
    //  検知してから completion を返す。これにより JS は「往復1件ずつ」送るようになり、
    //  高頻度送信でホストがリクエストを coalesce して取りこぼす齟齬（黒残り/見切れ）を防ぐ。
    //  resizeAckPending: ホスト確定待ちの resizeTo が存在するか
    //  resizeSelfDriven: 自分の setSize 起因の resized()（ホスト echo と区別するため）
    bool   resizeAckPending { false };
    bool   resizeSelfDriven { false };
    juce::uint32 resizeAckStartMs { 0 };
    juce::WebBrowserComponent::NativeFunctionCompletion pendingResizeCompletion;
    void resolveResizeAck();
    // Linux 埋め込み時のウィンドウ物理サイズ補正（transform = webViewDpr/peerScale）。
    //  Standalone は wrapperType で除外。setScaleFactor override と apply_layout から呼ぶ。
    void applyDisplayScale();

    // --- リサイズ落ち着き後の「強制再同期」用 ---
    //  高頻度リサイズ後、ホストのコンテナ窓が中間サイズで取り残され、editor が既に最終サイズだと
    //  resized() が発火せず再同期されない（黒残り/見切れが残る）。アイドル検出後に 1px ジグルで
    //  guiRequestResize と webView.setBounds を再発火させて収束させる。
    //  ※ ジグルは 2 tick に分割して間に ~16ms 空ける（同期連続 setBounds は WebKitGTK の描画を
    //    固める恐れがあるため。通常ドラッグは tick 間隔があり安全）。
    juce::uint32 lastResizeActivityMs { 0 };
    bool   settleReconcileDone { true };
    bool   resyncStep2Pending { false };
    int    resyncTargetW { 0 };
    int    resyncTargetH { 0 };
    
    // シャットダウン中フラグ（非同期イベントの早期リターンに使用）
    std::atomic<bool> isShuttingDown{ false };
    std::atomic<bool> initialParamsSent{ false };
    // OSネイティブダイアログ（NSOpenPanel等）表示中のカウンタ
    std::atomic<int> activeModalDialogs{ 0 };

#if defined(JUCE_WINDOWS)
    // ウィンドウ固有DPI監視（グローバルDPIではなく HWND 基準）
    double lastHwndScaleFactor { 0.0 };     // GetDpiForWindow→スケール換算
    int    lastHwndDpi        { 0 };        // 物理解像度DPI(Per-Monitor V2)
    void   pollAndMaybeNotifyDpiChange();   // タイマー内から呼ぶ
#endif
    
    // 初期パラメータ値送信フラグ（未使用のため削除）

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixCompare3AudioProcessorEditor)
};
