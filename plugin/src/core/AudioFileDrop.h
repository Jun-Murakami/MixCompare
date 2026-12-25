// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <juce_core/juce_core.h>

namespace MixCompare::AudioFileDrop
{
    /** 読み込める音声ファイルの種類。ファイル選択ダイアログとドラッグ＆ドロップで共通に使う。 */
    inline constexpr const char* supportedWildcard = "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.ogg;*.m4a;*.aac;*.ape";

    inline bool isSupported(const juce::File& file)
    {
        const auto extension = file.getFileExtension();
        return extension.isNotEmpty()
               && juce::StringArray::fromTokens(supportedWildcard, ";", {}).contains("*" + extension, true);
    }

    /** ドラッグ中に何度も呼ばれるので、拡張子だけで判断する（ディスクは見ない）。 */
    inline bool containsSupportedFile(const juce::StringArray& paths)
    {
        for (const auto& path : paths)
            if (isSupported(juce::File(path)))
                return true;

        return false;
    }

    /** ドロップされたもののうち読み込める音声ファイルだけを、名前順（数字は大小順）で返す。
        OS から届く並びは「つかんだファイルが先頭」になるため、そのままだと曲順が見た目と食い違う。 */
    inline juce::Array<juce::File> collect(const juce::StringArray& paths)
    {
        juce::Array<juce::File> files;

        for (const auto& path : paths)
        {
            const juce::File file(path);

            if (isSupported(file) && !file.isDirectory())
                files.add(file);
        }

        struct NaturalOrder
        {
            static int compareElements(const juce::File& a, const juce::File& b)
            {
                return a.getFullPathName().compareNatural(b.getFullPathName());
            }
        } order;

        files.sort(order, true);
        return files;
    }
}
