// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
// プレイリスト: 追加・並べ替え・選曲・M3U8・セッションへの保存。
#include "MixCompareKit.h"
#include "core/AudioFileDrop.h"
#include "core/PlaylistManager.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using namespace testkit;

namespace
{
juce::StringArray names(MixCompare3AudioProcessor& p)
{
    juce::StringArray result;
    for (const auto& item : p.getPlaylist())
        result.add(item.file.getFileName());
    return result;
}

juce::String currentName(MixCompare3AudioProcessor& p)
{
    const auto index = p.getCurrentPlaylistIndex();
    return index >= 0 ? names(p)[index] : juce::String();
}
} // namespace

TEST_CASE("Adding files: order, length, and the first one selected", "[playlist]")
{
    TempAudioFiles files;
    const auto processor = makeProcessor();
    auto& p = mixCompare(*processor);
    p.addFilesToPlaylist({ files.add("one.wav", 1.0), files.add("two.wav", 2.5, 44100.0), files.folder.getChildFile("missing.wav") });
    CHECK(names(p) == juce::StringArray { "one.wav", "two.wav" });
    CHECK_THAT(p.getPlaylist()[1].duration, Catch::Matchers::WithinAbs(2.5, 0.001));
    CHECK(currentName(p) == "one.wav");
}

TEST_CASE("Dropped files: only the audio files, in name order", "[playlist]")
{
    namespace drop = MixCompare::AudioFileDrop;
    TempAudioFiles files;
    const auto path = [&](const char* name) { return files.folder.getChildFile(name).getFullPathName(); };
    files.folder.getChildFile("folder.wav").createDirectory();

    CHECK(drop::containsSupportedFile({ path("notes.txt"), path("Mix.WAV") }));
    CHECK_FALSE(drop::containsSupportedFile({ path("notes.txt"), path("wav"), path("cover.png") }));
    CHECK_FALSE(drop::containsSupportedFile({}));

    juce::StringArray dropped;
    for (const auto& file : drop::collect({ path("mix 10.wav"), path("notes.txt"), path("folder.wav"),
                                            path("Mix 2.FLAC"), path("mix 1.m4a"), path("mix 3.ape") }))
        dropped.add(file.getFileName());
    CHECK(dropped == juce::StringArray { "mix 1.m4a", "Mix 2.FLAC", "mix 3.ape", "mix 10.wav" });
}

TEST_CASE("Reordering keeps the selected track and every length", "[playlist]")
{
    TempAudioFiles files;
    const auto processor = makeProcessor();
    auto& p = mixCompare(*processor);
    p.addFilesToPlaylist({ files.add("a.wav", 1.0), files.add("b.wav", 2.0), files.add("c.wav", 3.0) });
    p.getPlaylistManager()->selectItemByIndex(1);
    p.reorderPlaylist(1, 2);
    CHECK(names(p) == juce::StringArray { "a.wav", "c.wav", "b.wav" });
    CHECK(currentName(p) == "b.wav");
    p.reorderPlaylist(2, 0);
    CHECK(names(p) == juce::StringArray { "b.wav", "a.wav", "c.wav" });
    CHECK(currentName(p) == "b.wav");
    CHECK_THAT(p.getPlaylist()[2].duration, Catch::Matchers::WithinAbs(3.0, 0.001));
    p.reorderPlaylist(0, 9);
    CHECK(names(p) == juce::StringArray { "b.wav", "a.wav", "c.wav" });
}

TEST_CASE("Removing a track leaves the others", "[playlist]")
{
    TempAudioFiles files;
    const auto processor = makeProcessor();
    auto& p = mixCompare(*processor);
    p.addFilesToPlaylist({ files.add("a.wav", 1.0), files.add("b.wav", 1.0), files.add("c.wav", 1.0) });
    p.getPlaylistManager()->selectItemByIndex(2);
    p.removeFromPlaylist(p.getPlaylist()[0].id);
    CHECK(names(p) == juce::StringArray { "b.wav", "c.wav" });
    CHECK(currentName(p) == "c.wav");
    p.clearPlaylist();
    CHECK(p.getPlaylist().empty());
    CHECK(p.getCurrentPlaylistIndex() == -1);
}

TEST_CASE("Next and previous wrap around", "[playlist]")
{
    TempAudioFiles files;
    const auto processor = makeProcessor();
    auto& p = mixCompare(*processor);
    auto& list = *p.getPlaylistManager();
    CHECK_FALSE(list.selectNext());
    CHECK_FALSE(list.selectPrevious());
    p.addFilesToPlaylist({ files.add("a.wav", 1.0), files.add("b.wav", 1.0) });
    list.selectNext();
    CHECK(currentName(p) == "b.wav");
    list.selectNext();
    CHECK(currentName(p) == "a.wav");
    list.selectPrevious();
    CHECK(currentName(p) == "b.wav");
}

// 画面の曲のクリックと「前へ」「次へ」は、PLAYLIST_CURRENT_INDEX_NORM を動かして曲を選ぶ。曲がほかの理由で変わったときに
//  この値が古いままだと、同じ値への変更は捨てられるので、クリックしても曲が変わらなかった
TEST_CASE("The screen can choose any track after the track changed by itself", "[playlist]")
{
    TempAudioFiles files;
    const auto processor = makeProcessor();
    auto& p = mixCompare(*processor);
    const auto index = mc3::id::PLAYLIST_CURRENT_INDEX_NORM.getParamID();
    p.addFilesToPlaylist({ files.add("a.wav", 1.0), files.add("b.wav", 1.0), files.add("c.wav", 1.0) });
    const auto choose = [&](int i)
    {
        setParameter(p, index, static_cast<float>(i) / static_cast<float>(p.getPlaylist().size() - 1));
        return currentName(p);
    };
    CHECK(choose(2) == "c.wav");

    SECTION("chosen from the phone, or moved on at the end of a track")
    {
        p.selectPlaylistItem(0);
        CHECK(choose(2) == "c.wav");
        p.selectPreviousPlaylistItem();
        CHECK(currentName(p) == "b.wav");
        CHECK(choose(2) == "c.wav");
    }
    SECTION("reordered")
    {
        p.reorderPlaylist(2, 0); // c a b
        CHECK(currentName(p) == "c.wav");
        CHECK(choose(2) == "b.wav");
    }
    SECTION("another track removed")
    {
        CHECK(choose(1) == "b.wav");
        p.removeFromPlaylist(p.getPlaylist()[0].id); // b c
        CHECK(currentName(p) == "b.wav");
        CHECK(choose(1) == "c.wav");
        CHECK(choose(0) == "b.wav");
    }
    SECTION("a session restored")
    {
        juce::MemoryBlock data;
        p.getStateInformation(data);
        p.selectPlaylistItem(0);
        p.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        CHECK(currentName(p) == "c.wav");
        CHECK(choose(0) == "a.wav");
    }
}

TEST_CASE("M3U8: what is exported can be imported again", "[playlist]")
{
    TempAudioFiles files;
    const auto processor = makeProcessor();
    auto& p = mixCompare(*processor);
    const auto japanese = juce::String::fromUTF8("\xe3\x83\x9f\xe3\x83\x83\xe3\x82\xaf\xe3\x82\xb9 v1.2.wav"); // ミックス v1.2.wav
    p.addFilesToPlaylist({ files.add("plain.wav", 1.0), files.add(japanese, 2.0) });
    const auto list = files.folder.getChildFile("list.m3u8");
    p.exportPlaylistToM3U8(list);

    const auto other = makeProcessor();
    mixCompare(*other).importPlaylistFromM3U8(list);
    CHECK(names(mixCompare(*other)) == juce::StringArray { "plain.wav", japanese });
}

TEST_CASE("A session restores the playlist and the selected track", "[playlist][state]")
{
    TempAudioFiles files;
    const auto processor = makeProcessor();
    auto& p = mixCompare(*processor);
    const auto first = files.add("a.wav", 1.0);
    p.addFilesToPlaylist({ first, files.add("b.wav", 1.0), files.add("c.wav", 1.0) });
    p.getPlaylistManager()->selectItemByIndex(1);
    juce::MemoryBlock data;
    p.getStateInformation(data);

    const auto restored = makeProcessor();
    restored->setStateInformation(data.getData(), static_cast<int>(data.getSize()));
    CHECK(names(mixCompare(*restored)) == juce::StringArray { "a.wav", "b.wav", "c.wav" });
    CHECK(currentName(mixCompare(*restored)) == "b.wav");

    // 前の曲のファイルが無くなっていても、選んでいた曲は変わらない
    first.deleteFile();
    const auto withMissing = makeProcessor();
    withMissing->setStateInformation(data.getData(), static_cast<int>(data.getSize()));
    CHECK(names(mixCompare(*withMissing)) == juce::StringArray { "b.wav", "c.wav" });
    CHECK(currentName(mixCompare(*withMissing)) == "b.wav");
}
