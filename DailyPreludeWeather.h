// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include "DailyPreludeWeatherModel.h"
#include <limits>

#if JUCE_MAC
extern "C" void* studioWeatherCreate();
extern "C" void studioWeatherDestroy (void*);
extern "C" void studioWeatherCancel (void*);
extern "C" void studioWeatherLocate (void*, bool);
extern "C" void studioWeatherForecast (void*, double, double);
extern "C" void studioWeatherSearch (void*, const char*);
extern "C" const char* studioWeatherResult (void*);
#endif

namespace studio
{
// Owned only by Welcome; tick() on the message thread. Native requests are
// asynchronous and the mailbox is discarded when visibility/mode changes.
class PreludeWeather final
{
public:
    enum class Mode { off, current, city };
    struct City { juce::String name; weather::Coordinates coordinates; };

    explicit PreludeWeather (juce::PropertiesFile& p) : prefs (p)
    {
        mode = static_cast<Mode> (juce::jlimit (0, 2, prefs.getIntValue ("studio.weather.mode", 0)));
        fahrenheit = prefs.getBoolValue ("studio.weather.fahrenheit", true);
        city.name = prefs.getValue ("studio.weather.city");
        city.coordinates = { prefs.getDoubleValue ("studio.weather.latitude", 999.0),
                             prefs.getDoubleValue ("studio.weather.longitude", 999.0) };
        if (mode == Mode::city && (city.name.isEmpty() || ! city.coordinates.valid())) mode = Mode::off;
        const auto saved = juce::JSON::parse (prefs.getValue ("studio.weather.cache"));
        if (mode != Mode::off && saved.isObject()
            && saved.getProperty ("label", {}).toString() == label())
        {
            acceptForecast (saved, false);
        }
    }
    ~PreludeWeather() { stop();
       #if JUCE_MAC
        if (native != nullptr) studioWeatherDestroy (native);
       #endif
    }
    PreludeWeather (const PreludeWeather&) = delete;
    PreludeWeather& operator= (const PreludeWeather&) = delete;

    Mode selectedMode() const { return mode; }
    bool usesFahrenheit() const { return fahrenheit; }
    void setFahrenheit (bool value) { fahrenheit = value; prefs.setValue ("studio.weather.fahrenheit", value); prefs.saveIfNeeded(); }
    void start()
    {
        if (active) return;
        active = true;
        due = 0;
        status.clear();
        freshForThisSession = false;
    }
    void stop()
    {
        active = false;
        cancel();
        searching = false;
        cities.clear();
        choicesReady = false;
    }
    void turnOff()
    {
        mode = Mode::off;
        city = {};
        clearCache();
        cancel();
        searching = choicesReady = false;
        cities.clear();
        persistMode();
    }
    void currentLocation()
    {
        if (! active) return;
        abandonSearch();
        cancel();
        mode = Mode::current;
        city = {};
        clearCache();
        persistMode();
        request (true);
    }
    void selectCity (City selected)
    {
        if (! active || selected.name.isEmpty() || ! selected.coordinates.valid()) return;
        abandonSearch();
        cancel();
        mode = Mode::city;
        city = std::move (selected);
        city.coordinates = city.coordinates.approximate();
        clearCache();
        persistMode();
        request (false);
    }
    void searchCity (const juce::String& name)
    {
        if (! active || name.trim().length() < 2) return;
        cancel();
        searching = true;
        choicesReady = false;
        cities.clear();
        status = "Searching for city...";
       #if JUCE_MAC
        ensureNative();
        studioWeatherSearch (native, name.trim().substring (0, 120).toRawUTF8());
        begin();
       #else
        searching = false;
        status = "Weather is available on macOS";
       #endif
    }
    bool takeCityChoices (juce::Array<City>& result)
    {
        if (! choicesReady) return false;
        choicesReady = false;
        result = cities;
        cities.clear();
        return true;
    }
    void refresh()
    {
        if (! active || mode == Mode::off) return;
        abandonSearch();
        cancel();
        request (mode == Mode::current);
    }
    void tick()
    {
        if (! active) return;
        const auto now = juce::Time::getMillisecondCounterHiRes();
       #if JUCE_MAC
        if (pending && native != nullptr)
        {
            if (const char* message = studioWeatherResult (native))
            {
                const auto result = juce::JSON::parse (juce::String::fromUTF8 (message));
                const bool wasSearch = searching;
                cancel();
                const auto error = result.getProperty ("error", {}).toString();
                const auto kind = result.getProperty ("kind", {}).toString();
                const auto data = result.getProperty ("data", {});
                if (error.isNotEmpty()) status = error;
                else if (wasSearch && kind == "cities") parseCities (data);
                else if (! wasSearch && kind == "forecast")
                {
                    if (! acceptForecast (data, true)) status = "Invalid weather response";
                    else status.clear();
                }
                else status = "Weather response unavailable";
                searching = false;
                due = now + weather::refreshMillis;
            }
            else if (now >= deadline)
            {
                cancel();
                searching = false;
                status = "Weather request timed out";
                due = now + weather::refreshMillis;
            }
        }
       #endif
        if (! pending && ! searching && ! choicesReady && mode != Mode::off && now >= due)
            request (false);
    }

    juce::String summary() const
    {
        if (mode == Mode::off && ! searching)
            return status.isNotEmpty() ? status : "Weather off  /  Settings...";
        if (searching) return "Searching for city...";
        if (! hasCache()) return status.isNotEmpty() ? status : "Checking local weather...";
        using juce::String;
        const auto degree = String::charToString (0x00b0);
        auto temp = [&] (double c) { return String (weather::displayTemperature (c, fahrenheit)) + degree; };
        const auto text = weather::conditions (code);
        return temp (temperature) + (fahrenheit ? "F" : "C") + "  /  "
            + String::fromUTF8 (text.data(), (int) text.size()) + "  /  H " + temp (high) + " L " + temp (low);
    }
    juce::String attribution() const
    {
        if (mode == Mode::off || ! hasCache()) return {};
        const auto stamp = juce::Time (updated).formatted ("%b %d, %I:%M %p");
        const bool cached = ! freshForThisSession || status.isNotEmpty() || pending
            || juce::Time::currentTimeMillis() - updated > static_cast<juce::int64> (weather::refreshMillis);
        const auto displayLabel = mode == Mode::current && cached ? String ("Last known area") : label();
        return displayLabel + " | " + (cached ? "Cached " : "Updated ")
            + stamp + " | Open-Meteo";
    }
    void cancelCitySelection()
    {
        if (status != "Choose a matching city") return;
        status.clear();
        due = 0;
    }
    juce::String failure() const { return status; }

private:
    using String = juce::String;
    using var = juce::var;
    juce::PropertiesFile& prefs;
    Mode mode = Mode::off;
    City city;
    juce::Array<City> cities;
    bool fahrenheit = true, active = false, pending = false, searching = false, choicesReady = false;
    bool freshForThisSession = false;
    double due = 0, deadline = 0, temperature = 0, high = 0, low = 0;
    int code = -1;
    juce::int64 updated = 0;
    String status;
    void* native = nullptr;

    String label() const { return mode == Mode::current ? String ("Current location") : city.name; }
    bool hasCache() const
    {
        const auto age = juce::Time::currentTimeMillis() - updated;
        return updated > 0 && age >= 0 && age <= weather::cacheLifetimeMillis;
    }
    void ensureNative()
    {
       #if JUCE_MAC
        if (native == nullptr) native = studioWeatherCreate();
       #endif
    }
    void begin()
    {
        pending = true;
        deadline = juce::Time::getMillisecondCounterHiRes() + weather::timeoutMillis;
    }
    void cancel()
    {
       #if JUCE_MAC
        if (native != nullptr) studioWeatherCancel (native);
       #endif
        pending = false;
    }
    void request (bool prompt)
    {
        if (! active || mode == Mode::off || searching) return;
        due = juce::Time::getMillisecondCounterHiRes() + weather::refreshMillis;
       #if JUCE_MAC
        ensureNative();
        status = "Updating weather...";
        if (mode == Mode::current) studioWeatherLocate (native, prompt);
        else studioWeatherForecast (native, city.coordinates.latitude, city.coordinates.longitude);
        begin();
       #else
        status = "Weather is available on macOS";
       #endif
    }
    void abandonSearch()
    {
        searching = choicesReady = false;
        cities.clear();
    }
    void clearCache()
    {
        freshForThisSession = false;
        updated = 0;
        status.clear();
        prefs.removeValue ("studio.weather.cache");
    }
    void persistMode()
    {
        prefs.setValue ("studio.weather.mode", (int) mode);
        if (mode == Mode::city)
        {
            prefs.setValue ("studio.weather.city", city.name);
            prefs.setValue ("studio.weather.latitude", city.coordinates.latitude);
            prefs.setValue ("studio.weather.longitude", city.coordinates.longitude);
        }
        else
        {
            prefs.removeValue ("studio.weather.city");
            prefs.removeValue ("studio.weather.latitude");
            prefs.removeValue ("studio.weather.longitude");
        }
        prefs.saveIfNeeded();
    }
    static double number (const var& value)
    {
        if (! (value.isDouble() || value.isInt() || value.isInt64()))
            return std::numeric_limits<double>::quiet_NaN();
        return (double) value;
    }
    static var first (const var& value)
    {
        const auto* list = value.getArray();
        return list != nullptr && ! list->isEmpty() ? list->getFirst() : var();
    }
    bool acceptForecast (const var& data, bool fromNetwork)
    {
        double temp, max, min, weatherCode;
        juce::int64 stamp;
        if (fromNetwork)
        {
            auto current = data.getProperty ("current", {});
            auto daily = data.getProperty ("daily", {});
            temp = number (current.getProperty ("temperature_2m", {}));
            weatherCode = number (current.getProperty ("weather_code", {}));
            max = number (first (daily.getProperty ("temperature_2m_max", {})));
            min = number (first (daily.getProperty ("temperature_2m_min", {})));
            stamp = juce::Time::currentTimeMillis();
        }
        else
        {
            temp = number (data.getProperty ("temperature", {}));
            max = number (data.getProperty ("high", {}));
            min = number (data.getProperty ("low", {}));
            weatherCode = number (data.getProperty ("code", {}));
            stamp = (juce::int64) data.getProperty ("updated", (juce::int64) 0);
        }
        if (! weather::usableTemperature (temp) || ! weather::usableTemperature (max)
            || ! weather::usableTemperature (min) || max < min || ! std::isfinite (weatherCode)
            || weatherCode < 0 || weatherCode > 99 || std::floor (weatherCode) != weatherCode || stamp <= 0) return false;
        temperature = temp; high = max; low = min; code = (int) weatherCode; updated = stamp;
        if (fromNetwork)
        {
            freshForThisSession = true;
            auto* snapshot = new juce::DynamicObject();
            snapshot->setProperty ("label", label());
            snapshot->setProperty ("temperature", temperature);
            snapshot->setProperty ("high", high);
            snapshot->setProperty ("low", low);
            snapshot->setProperty ("code", code);
            snapshot->setProperty ("updated", updated);
            prefs.setValue ("studio.weather.cache", juce::JSON::toString (var (snapshot), true));
            prefs.saveIfNeeded();
        }
        return true;
    }
    void parseCities (const var& data)
    {
        cities.clear();
        const auto rows = data.getProperty ("results", {});
        if (const auto* array = rows.getArray())
            for (const auto& row : *array)
            {
                City entry;
                entry.name = row.getProperty ("name", {}).toString();
                entry.coordinates = { number (row.getProperty ("latitude", {})), number (row.getProperty ("longitude", {})) };
                if (entry.name.isEmpty() || ! entry.coordinates.valid()) continue;
                const auto region = row.getProperty ("admin1", {}).toString();
                const auto country = row.getProperty ("country", {}).toString();
                if (region.isNotEmpty() && region != entry.name) entry.name += ", " + region;
                if (country.isNotEmpty()) entry.name += ", " + country;
                entry.coordinates = entry.coordinates.approximate();
                cities.add (std::move (entry));
                if (cities.size() == 8) break;
            }
        status = cities.isEmpty() ? "No matching cities" : "Choose a matching city";
        choicesReady = ! cities.isEmpty();
    }
};
}
