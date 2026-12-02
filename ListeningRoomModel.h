// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string_view>
#include <cstddef>
namespace studio::listening
{
constexpr std::size_t maximumStations = 5000;
constexpr std::size_t maximumStreams = 12;
constexpr double connectTimeoutMs = 18000.0;
constexpr bool httpsStream (std::string_view url)
{
    if (url.size() <= 8 || url.size() > 2048 || ! url.starts_with ("https://")) return false;
    const auto tail = url.substr (8);
    const auto end = tail.find_first_of ("/?#");
    const auto host = tail.substr (0, end);
    if (host.empty() || host.find ('@') != std::string_view::npos) return false;
    for (auto c : url)
        if (static_cast<unsigned char> (c) <= 32 || c == '\\') return false;
    return true;
}
struct Failover
{
    std::size_t count = 0, index = 0;
    constexpr void reset (std::size_t endpoints) { count = endpoints; index = 0; }
    constexpr bool advance()
    {
        if (index + 1 >= count) return false;
        ++index;
        return true;
    }
};
}
