// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
// 共通テスト（support/CommonProcessorTests.cpp）に渡す、この製品の事情。
#pragma once

#include "TestKit.h"
#include "ParameterIDs.h"

#include <vector>

namespace product
{
inline constexpr bool kSupportsMono = false;
// 入力の NaN / Inf を取り除くか
inline constexpr bool kSanitisesInput = true;
// 再生中だけの値などで、保存しないパラメータの ID
// （inline にしないこと: clang は inline 変数を同じファイルの普通の const より先に初期化するので、まだ空の
//  ParameterID を読んで macOS では起動時に落ちる）
static const std::vector<juce::String> kParametersNotSaved {
    mc3::id::TRANSPORT_PLAYING.getParamID(), mc3::id::TRANSPORT_SEEK_NORM.getParamID(),
    mc3::id::PLAYLIST_CURRENT_INDEX_NORM.getParamID(), mc3::id::HOST_SYNC_CAPABLE.getParamID()
};
// 音を比べるテストの前に整えること: 曲を入れていないので、DAW 側の音を選ぶ
inline void prepareForRendering(juce::AudioProcessor& p)
{
    testkit::setParameter(p, mc3::id::SOURCE_SELECT.getParamID(), 0.0f);
    testkit::setParameter(p, mc3::id::HOST_SYNC_ENABLED.getParamID(), 0.0f);
}
} // namespace product
