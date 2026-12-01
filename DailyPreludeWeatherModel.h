// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <string_view>

namespace studio::weather
{
struct Coordinates
{
    double latitude = 0, longitude = 0;
    bool valid() const
    {
        return std::isfinite (latitude) && std::isfinite (longitude)
            && latitude >= -90 && latitude <= 90 && longitude >= -180 && longitude <= 180;
    }
    Coordinates approximate() const
    {
        return { std::round (latitude * 10.0) / 10.0, std::round (longitude * 10.0) / 10.0 };
    }
};

inline constexpr std::string_view conditions (int code)
{
    switch (code)
    {
        case 0: return "Clear";
        case 1: return "Mostly clear";
        case 2: return "Partly cloudy";
        case 3: return "Overcast";
        case 45: case 48: return "Fog";
        case 51: case 53: case 55: return "Drizzle";
        case 56: case 57: return "Freezing drizzle";
        case 61: case 63: case 65: return "Rain";
        case 66: case 67: return "Freezing rain";
        case 71: case 73: case 75: case 77: return "Snow";
        case 80: case 81: case 82: return "Rain showers";
        case 85: case 86: return "Snow showers";
        case 95: return "Thunderstorm";
        case 96: case 99: return "Thunderstorm / hail";
        default: return "Conditions unavailable";
    }
}
inline constexpr double refreshMillis = 30 * 60 * 1000.0;
inline constexpr double timeoutMillis = 45000.0;
inline constexpr double cacheLifetimeMillis = 24 * 60 * 60 * 1000.0;
inline bool usableTemperature (double c) { return std::isfinite (c) && c >= -100 && c <= 70; }
inline int displayTemperature (double c, bool fahrenheit)
{
    return (int) std::lround (fahrenheit ? c * 1.8 + 32.0 : c);
}
}
