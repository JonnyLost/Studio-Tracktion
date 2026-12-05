// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <string_view>

namespace studio::prelude
{
// Local civil dates; month is 1..12. Keep evidence and uncertainty with
// each record. Text is original short editorial copy, not scraped passages.
enum class Category { premiere, birthday, death, milestone, recording, publication, technology };
struct Entry
{
    int month, day, year;
    Category category;
    std::string_view id, title, detail, sourceName, sourceUrl;
};

// Small verified seed, deliberately not presented as a complete almanac.
// Expand in reviewed batches; never manufacture a fact for an empty day.
inline constexpr std::array entries {
    Entry { 12, 1, 1957, Category::premiere, "agon-stage-premiere",
        "Stravinsky: Agon", "New York City Ballet gives the stage premiere of Agon, with music by Igor Stravinsky and choreography by George Balanchine.",
        "Library of Congress", "https://www.loc.gov/item/today-in-history/december-01" },
    Entry { 12, 5, 1791, Category::death, "mozart-death",
        "Mozart dies", "Wolfgang Amadeus Mozart dies in Vienna, leaving his Requiem unfinished.",
        "Salzburg Mozarteum Foundation", "https://mozarteum.at/en/press_release/on-the-230th-anniversary-of-wolfgang-amade-mozarts-death-on-5-december" },
    Entry { 12, 11, 1803, Category::birthday, "berlioz-birth",
        "Hector Berlioz born", "Hector Berlioz is born in La Cote-Saint-Andre, France.",
        "Paris Opera", "https://www.operadeparis.fr/en/artists/hector-berlioz" },
    Entry { 12, 17, 1770, Category::milestone, "beethoven-baptism",
        "Beethoven's baptism", "Ludwig van Beethoven is baptized in Bonn. His precise birth date is uncertain.",
        "Beethoven-Haus Bonn", "https://www.beethoven.de/en/g/zeittafel-beethoven-in-bonn" },
    Entry { 12, 22, 1858, Category::birthday, "puccini-birth",
        "Giacomo Puccini born", "Giacomo Puccini is born in Lucca, Italy.",
        "Centro Studi Giacomo Puccini", "https://puccini.it/giacomo-puccini/" }
};

inline constexpr bool leapYear (int year)
{
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

inline constexpr int monthDays (int year, int month)
{
    constexpr std::array days { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month < 1 || month > 12) return 0;
    return days[(std::size_t) (month - 1)] + (month == 2 && leapYear (year) ? 1 : 0);
}
struct Date
{
    int year, month, day;
    constexpr bool valid() const { return year > 0 && day > 0 && day <= monthDays (year, month); }
    constexpr Date next() const
    {
        if (! valid()) return {};
        if (day < monthDays (year, month)) return { year, month, day + 1 };
        if (month < 12) return { year, month + 1, 1 };
        return { year + 1, 1, 1 };
    }
};
constexpr bool matches (Date date, const Entry& item)
{
    return date.valid() && date.year >= item.year && date.month == item.month && date.day == item.day;
}
constexpr const Entry* today (Date date)
{
    for (const auto& item : entries)
        if (matches (date, item)) return &item;
    return nullptr;
}
struct Anniversary { const Entry* entry = nullptr; Date date {}; };
// At most three upcoming dated entries, excluding today; no phantom
// anniversaries on dates without a record and no fabricated leap-day dates.
constexpr std::array<Anniversary, 3> upcoming (Date date)
{
    std::array<Anniversary, 3> result {};
    if (! date.valid()) return result;
    std::size_t count = 0;
    for (int distance = 1; distance <= 31 && count < result.size(); ++distance)
    {
        date = date.next();
        for (const auto& item : entries)
            if (matches (date, item) && count < result.size())
                result[count++] = { &item, date };
    }
    return result;
}
constexpr bool catalogValid()
{
    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        const auto& a = entries[i];
        if (! Date { a.year, a.month, a.day }.valid() || a.id.empty() || a.title.empty() || a.detail.empty()
            || a.sourceName.empty() || ! a.sourceUrl.starts_with ("https://")) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (entries[j].id == a.id) return false;
    }
    return true;
}
static_assert (catalogValid());
}
