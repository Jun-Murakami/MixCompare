// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
// MixCompare 専用のテストの小道具。
#pragma once

#include "TestKit.h"
#include "PluginProcessor.h"
#include "ParameterIDs.h"

inline MixCompare3AudioProcessor& mixCompare(juce::AudioProcessor& p)
{
    return dynamic_cast<MixCompare3AudioProcessor&>(p);
}

// 一時フォルダに WAV を作る。オブジェクトが消えるときにフォルダごと片付ける
class TempAudioFiles
{
public:
    TempAudioFiles()
        : folder(juce::File::getSpecialLocation(juce::File::tempDirectory)
                     .getNonexistentChildFile("MixCompare-tests", ""))
    {
        folder.createDirectory();
    }
    ~TempAudioFiles() { folder.deleteRecursively(); }

    juce::File add(const juce::String& name, double seconds, double sampleRate = 48000.0)
    {
        const auto file = folder.getChildFile(name);
        const auto audio = testkit::sine(sampleRate, 440.0, -12.0, juce::roundToInt(seconds * sampleRate));
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(file);
        const auto writer = juce::WavAudioFormat().createWriterFor(
            stream, juce::AudioFormatWriterOptions().withSampleRate(sampleRate).withNumChannels(2).withBitsPerSample(24));
        writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
        return file;
    }

    const juce::File folder;
};
