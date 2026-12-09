// SPDX-License-Identifier: GPL-3.0-or-later
#include "../EnvironmentSelection.h"
#include "../EnvironmentTemplates.h"
#include "../DailyPreludeCatalog.h"
#include "../DailyPreludeWeatherModel.h"
#include "../ListeningRoomModel.h"
#include <limits>

#include <cassert>
#include <iostream>

int main()
{
    using namespace studio::environments;
    static_assert (sceneCount == 5);
    static_assert (eligibleMask (0) == allScenesMask);
    static_assert (eligibleMask (-1) == allScenesMask);
    static_assert (eligibleMask (1 << 7) == allScenesMask);
    static_assert (nextScene (-1, allScenesMask, Rotation::sequential, 0) == 0);
    static_assert (nextScene (0, allScenesMask, Rotation::sequential, 0) == 1);
    static_assert (nextScene (4, allScenesMask, Rotation::sequential, 0) == 0);
    static_assert (nextScene (1, 0b10100, Rotation::sequential, 0) == 2);
    static_assert (nextScene (2, 0b10100, Rotation::sequential, 0) == 4);
    static_assert (nextScene (4, 0b10100, Rotation::sequential, 0) == 2);
    static_assert (nextScene (3, allScenesMask, Rotation::fixed, 0) == 3);
    static_assert (nextScene (-1, allScenesMask, Rotation::fixed, 0) == 0);
    static_assert (nextScene (0, 1, Rotation::random, 123) == 0);
    constexpr std::array<int, 3> mixedCatalogue { 0, 6, 12 };
    static_assert (nextEligibleScene (12, 15, mixedCatalogue, Rotation::sequential, 0) == 0);
    static_assert (nextEligibleScene (6, 15, mixedCatalogue, Rotation::random, 1) == 12);
    static_assert (nextEligibleScene (9, 15, mixedCatalogue, Rotation::fixed, 0) == 9);
    static_assert (nextEligibleScene (-1, 15, mixedCatalogue, Rotation::fixed, 0) == 0);
    static_assert (nextEligibleScene (5, 9, {}, Rotation::sequential, 0) == 6);
    static_assert (nextEligibleScene (0, 0, {}, Rotation::random, 0) == -1);

    for (int previous = 0; previous < sceneCount; ++previous)
        for (std::uint32_t draw = 0; draw < 100; ++draw)
        {
            const auto selected = nextScene (previous, allScenesMask, Rotation::random, draw);
            assert (selected >= 0 && selected < sceneCount && selected != previous);
        }
    for (std::uint32_t draw = 0; draw < 100; ++draw)
    {
        const auto scene = nextScene (2, 0b10100, Rotation::random, draw);
        assert (scene == 4);
    }
    for (const auto& p : templates)
    {
        if (p.count <= 0 || p.count > 16 || p.bpm < 40 || p.bpm > 200
            || p.room < -1 || p.room >= (int) studio::spatial::factoryRooms.size()
            || &plan (p.id) != &p) return 1;
        for (int i = 0; i < p.count; ++i)
        {
            if (std::string_view (p.tracks[i].name).empty() || (p.tracks[i].stage && p.room < 0)) return 1;
            for (int j = 0; j < i; ++j)
                if (std::string_view (p.tracks[i].name) == p.tracks[j].name) return 1;
        }
    }
    if (templates.size() != 6 || plan (TemplateId::film).activity != studio::Activity::score
        || plan (TemplateId::empty).count != 1 || plan (TemplateId::chamber).count != 4) return 1;
    using namespace studio::prelude;
    static_assert (catalogValid());
    static_assert (today ({ 2026, 12, 1 })->year == 1957);
    static_assert (today ({ 1956, 12, 1 }) == nullptr);
    static_assert (today ({ 2026, 12, 2 }) == nullptr);
    static_assert (today ({ 2026, 2, 29 }) == nullptr);
    static_assert (Date { 2028, 2, 28 }.next().day == 29);
    static_assert (Date { 2028, 2, 29 }.next().month == 3);
    static_assert (Date { 2026, 12, 31 }.next().year == 2027);
    constexpr auto december = upcoming ({ 2026, 12, 1 });
    static_assert (december[0].date.day == 5 && december[1].date.day == 11 && december[2].date.day == 17);
    static_assert (upcoming ({ 2026, 11, 30 })[0].date.month == 12);
    static_assert (upcoming ({ 2026, 6, 1 })[0].entry == nullptr);
    using namespace studio::weather;
    static_assert (conditions (0) == "Clear");
    static_assert (conditions (95) == "Thunderstorm");
    static_assert (conditions (999) == "Conditions unavailable");
    if (! Coordinates { 32.75, -97.33 }.valid()
        || Coordinates { 91.0, 0.0 }.valid()
        || Coordinates { std::numeric_limits<double>::quiet_NaN(), 0 }.valid()) return 1;
    auto approximate = Coordinates { 32.734, -97.326 }.approximate();
    if (std::abs (approximate.latitude - 32.7) > 0.00001
        || std::abs (approximate.longitude + 97.3) > 0.00001
        || displayTemperature (0, true) != 32 || displayTemperature (20, true) != 68
        || displayTemperature (-5, false) != -5 || usableTemperature (999)
        || refreshMillis != 1800000.0) return 1;
    using namespace studio::listening;
    static_assert (httpsStream ("https://stream.wqxr.org/wqxr-web"));
    static_assert (! httpsStream ("http://example.com/stream"));
    static_assert (! httpsStream ("file:///tmp/music.wav"));
    static_assert (! httpsStream ("https://user@host/stream"));
    static_assert (! httpsStream ("https:///stream"));
    Failover endpoints;
    endpoints.reset (3);
    if (! endpoints.advance() || endpoints.index != 1 || ! endpoints.advance() || endpoints.index != 2
        || endpoints.advance()) return 1;
    endpoints.reset (1);
    if (endpoints.advance()) return 1;
    std::cout << "Studio Environments, Daily Prelude and Listening Room model passed.\n";
}
