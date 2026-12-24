// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
// トランスポートの位置とループの計算。
#include "MixCompareKit.h"
#include "core/TransportManager.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using namespace testkit;
using Catch::Matchers::WithinAbs;

TEST_CASE("Transport: positions, end of the track, and loops", "[transport]")
{
    const auto processor = makeProcessor();
    auto& transport = *mixCompare(*processor).getTransportManager();
    transport.setDuration(10.0);
    transport.setLoopEnabled(false);

    SECTION("seeking stays inside the track")
    {
        transport.seek(4.0);
        CHECK_THAT(transport.getPosition(), WithinAbs(4.0, 1.0e-9));
        transport.seek(99.0);
        CHECK_THAT(transport.getPosition(), WithinAbs(10.0, 1.0e-9));
        transport.seek(-1.0);
        CHECK_THAT(transport.getPosition(), WithinAbs(0.0, 1.0e-9));
    }

    SECTION("the position moves only while playing, and playing ends at the end")
    {
        transport.seek(9.0);
        transport.updatePosition(0.5);
        CHECK_THAT(transport.getPosition(), WithinAbs(9.0, 1.0e-9));
        transport.play();
        transport.updatePosition(0.5);
        CHECK_THAT(transport.getPosition(), WithinAbs(9.5, 1.0e-9));
        transport.updatePosition(2.0);
        CHECK_THAT(transport.getPosition(), WithinAbs(10.0, 1.0e-9));
        CHECK_FALSE(transport.isPlaying());
    }

    SECTION("a loop returns to its start by the overshoot")
    {
        transport.setLoopRange(2.0, 5.0);
        transport.setLoopEnabled(true);
        transport.seek(4.9);
        transport.play();
        transport.updatePosition(0.3);
        CHECK_THAT(transport.getPosition(), WithinAbs(2.2, 1.0e-9));
        CHECK(transport.isPlaying());
    }
}

TEST_CASE("Seeking by seconds works again at the same position", "[transport]")
{
    TempAudioFiles files;
    const auto processor = makeProcessor();
    auto& p = mixCompare(*processor);
    p.addFilesToPlaylist({ files.add("a.wav", 4.0) });
    CHECK(p.requestSeek(3.0));
    p.getTransportManager()->setPosition(3.5);
    CHECK(p.requestSeek(3.0));
    CHECK_THAT(p.getTransportManager()->getPosition(), WithinAbs(3.0, 1.0e-6));
}
