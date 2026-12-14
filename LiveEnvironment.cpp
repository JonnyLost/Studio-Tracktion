// SPDX-License-Identifier: GPL-3.0-or-later
#include "LiveEnvironment.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>

namespace studio::live
{
using namespace juce;
namespace
{
namespace fs = std::filesystem;
constexpr int64 maxEncoded = 64 * 1024 * 1024;
constexpr int64 maxAnimation = 32 * 1024 * 1024;

fs::path pathOf (const File& file)
{
    return fs::path (reinterpret_cast<const char8_t*> (file.getFullPathName().toRawUTF8()));
}

bool packageTree (const File& folder)
{
    std::error_code error;
    const auto root = pathOf (folder);
    if (! fs::is_directory (fs::symlink_status (root, error)) || error) return false;
    int64 total = 0;
    int count = 0;
    for (fs::recursive_directory_iterator it (root, error), end; ! error && it != end; it.increment (error))
    {
        auto status = it->symlink_status (error);
        if (error || ++count > 256 || it.depth() > 8) return false;
        if (fs::is_directory (status)) continue;
        if (! fs::is_regular_file (status)) return false;
        const auto size = it->file_size (error);
        if (error || size > static_cast<uint64_t> (maxEncoded - total)) return false;
        total += static_cast<int64> (size);
    }
    return ! error;
}

File resource (const File& folder, const var& value)
{
    if (! value.isString()) return {};
    const auto relative = value.toString();
    if (relative.isEmpty() || relative.containsAnyOf ("\\:") || relative.contains ("//")
        || relative.startsWithChar ('/') || relative.endsWithChar ('/')) return {};
    auto file = folder;
    for (const auto& part : StringArray::fromTokens (relative, "/", ""))
    {
        if (part.isEmpty() || part == "." || part == "..") return {};
        file = file.getChildFile (part);
        std::error_code error;
        if (fs::is_symlink (fs::symlink_status (pathOf (file), error)) || error) return {};
    }
    return file;
}

struct ImageHeader
{
    int width = 0, height = 0, pngType = -1;
};

ImageHeader dimensions (const MemoryBlock& data)
{
    auto* p = static_cast<const uint8_t*> (data.getData());
    const auto n = data.getSize();
    if (n >= 29 && std::memcmp (p, "\x89PNG\r\n\x1a\n", 8) == 0
        && ByteOrder::bigEndianInt (p + 8) == 13 && std::memcmp (p + 12, "IHDR", 4) == 0)
    {
        const auto width = ByteOrder::bigEndianInt (p + 16), height = ByteOrder::bigEndianInt (p + 20);
        if (width <= 4096 && height <= 2160)
            return { static_cast<int> (width), static_cast<int> (height), p[25] };
        return {};
    }
    if (n < 4 || p[0] != 0xff || p[1] != 0xd8) return {};
    for (size_t i = 2; i + 4 <= n;)
    {
        if (p[i++] != 0xff) return {};
        while (i < n && p[i] == 0xff) ++i;
        if (i + 3 > n) return {};
        const auto marker = p[i++];
        if (marker == 0xda || marker == 0xd9) return {};
        const auto length = ByteOrder::bigEndianShort (p + i);
        if (length < 2 || length > n - i) return {};
        if (marker == 0xc0 || marker == 0xc1 || marker == 0xc2)
        {
            if (length < 8) return {};
            return { ByteOrder::bigEndianShort (p + i + 5), ByteOrder::bigEndianShort (p + i + 3), -1 };
        }
        i += length;
    }
    return {};
}

bool readBounded (const File& file, MemoryBlock& data, int64 limit)
{
    FileInputStream stream (file);
    if (! stream.openedOk() || stream.getTotalLength() <= 0 || stream.getTotalLength() > limit) return false;
    return stream.readIntoMemoryBlock (data, static_cast<ssize_t> (limit + 1)) <= static_cast<size_t> (limit);
}

Image decode (const File& file, int width, int height, int pngType = -1, bool exact = false,
              int64* budget = nullptr)
{
    MemoryBlock bytes;
    if (! readBounded (file, bytes, maxEncoded)) return {};
    const auto header = dimensions (bytes);
    if (header.width <= 0 || header.height <= 0 || header.width > width || header.height > height
        || (exact && (header.width != width || header.height != height))
        || (pngType >= 0 && header.pngType != pngType)) return {};
    const auto cost = int64 (header.width) * header.height * 4;
    if (budget != nullptr && cost > *budget) return {};
    auto image = ImageFileFormat::loadFrom (bytes.getData(), bytes.getSize());
    if (image.getWidth() != header.width || image.getHeight() != header.height) return {};
    if (budget != nullptr) *budget -= cost;
    return image;
}

bool integer (const var& value, int64 lo, int64 hi)
{
    return (value.isInt() || value.isInt64()) && int64 (value) >= lo && int64 (value) <= hi;
}

bool unit (const var& value)
{
    if (! (value.isInt() || value.isInt64() || value.isDouble())) return false;
    const double n = value;
    return std::isfinite (n) && n >= 0 && n <= 1;
}

bool validId (const String& id)
{
    return id.isNotEmpty() && id.length() <= 128
        && id.containsOnly ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-");
}

bool text (const var& value, int max)
{
    return value.isString() && value.toString().length() <= max;
}

bool boundedJsonDepth (const MemoryBlock& bytes)
{
    int depth = 0;
    bool quoted = false, escaped = false;
    for (const char c : std::string_view (static_cast<const char*> (bytes.getData()), bytes.getSize()))
    {
        if (escaped) { escaped = false; continue; }
        if (quoted && c == '\\') { escaped = true; continue; }
        if (c == '"') { quoted = ! quoted; continue; }
        if (quoted) continue;
        if ((c == '{' || c == '[') && ++depth > 24) return false;
        if ((c == '}' || c == ']') && --depth < 0) return false;
    }
    return depth == 0 && ! quoted;
}

Image smallPreview (const Image& image)
{
    const auto scale = jmin (1.0f, 512.0f / float (jmax (image.getWidth(), image.getHeight())));
    return image.rescaled (jmax (1, roundToInt (image.getWidth() * scale)),
                           jmax (1, roundToInt (image.getHeight() * scale)),
                           Graphics::highResamplingQuality);
}

bool manifest (const File& folder, var& json, Entry& entry, String& error)
{
    MemoryBlock bytes;
    if (! readBounded (resource (folder, var ("manifest.json")), bytes, 256 * 1024)
        || ! boundedJsonDepth (bytes)
        || JSON::parse (bytes.toString(), json).failed() || ! json.isObject())
    {
        error = "Invalid environment manifest.";
        return false;
    }
    if (! integer (json["schemaVersion"], 1, 1))
    {
        error = "Unsupported environment schema version.";
        return false;
    }
    entry = { json["id"].toString(), json["name"].toString(), json["description"].toString(), folder };
    const auto* tags = json["tags"].getArray();
    if (! json["id"].isString() || ! validId (entry.id) || entry.id.startsWithIgnoreCase ("studio.factory.")
        || ! text (json["name"], 128) || entry.name.trim().isEmpty()
        || (json.hasProperty ("description") && ! text (json["description"], 512))
        || (json.hasProperty ("thumbnail") && ! json["thumbnail"].isString())
        || (json.hasProperty ("tags") && (tags == nullptr || tags->size() > 16
            || std::any_of (tags->begin(), tags->end(), [] (const var& tag) { return ! text (tag, 32); })))
        || ! json["layers"].isArray() || json["layers"].size() > 8)
    {
        error = "Invalid scene identity or metadata.";
        return false;
    }
    return true;
}

Layer readLayer (const var& spec, const File& folder, const Image& base, int64& budget)
{
    Layer layer;
    const auto type = spec["type"].toString();
    layer.snow = type == "snow";
    if (type != "spriteLoop" && type != "videoLoop" && ! layer.snow) return {};
    const auto* bounds = spec["bounds"].getArray();
    if (bounds == nullptr || bounds->size() != 4 || ! unit (spec["opacity"])
        || ! std::all_of (bounds->begin(), bounds->end(), unit)) return {};
    const double x = (*bounds)[0], y = (*bounds)[1], w = (*bounds)[2], h = (*bounds)[3];
    if (w <= 0 || h <= 0 || x + w > 1 || y + h > 1) return {};
    layer.bounds = { float (x), float (y), float (w), float (h) };
    layer.opacity = float (spec["opacity"]);
    if (type == "videoLoop")
    {
        const auto file = resource (folder, spec["file"]);
        if (! file.hasFileExtension ("mp4") || ! file.existsAsFile() || file.getSize() < 16
            || file.getSize() > 32 * 1024 * 1024) return {};
        FileInputStream stream (file);
        char header[12] {};
        if (! stream.openedOk() || stream.read (header, 12) != 12
            || std::memcmp (header + 4, "ftyp", 4) != 0) return {};
        layer.videoResource = spec["file"].toString();
        return layer; // AVFoundation validates the actual tracks before playback.
    }
    if (layer.snow)
    {
        if (! integer (spec["seed"], 0, 0xffffffffLL) || ! unit (spec["density"]) || ! unit (spec["speed"])) return {};
        layer.seed = uint32_t (int64 (spec["seed"]));
        layer.density = float (spec["density"]);
        layer.speed = float (spec["speed"]);
        layer.image = decode (resource (folder, spec["mask"]), base.getWidth(), base.getHeight(), 0, true, &budget);
        if (layer.image.isValid())
        {
            Rectangle<int> nonzero;
            Image::BitmapData pixels (layer.image, Image::BitmapData::readOnly);
            for (int y = 0; y < pixels.height; ++y)
            {
                int first = -1, last = 0;
                for (int x = 0; x < pixels.width; ++x)
                    if (pixels.getPixelColour (x, y).getRed() > 0)
                    {
                        if (first < 0) first = x;
                        last = x;
                    }
                if (first >= 0) nonzero = nonzero.getUnion ({ first, y, last - first + 1, 1 });
            }
            layer.bounds = layer.bounds.getIntersection (Rectangle<float> (
                float (nonzero.getX()) / pixels.width, float (nonzero.getY()) / pixels.height,
                float (nonzero.getWidth()) / pixels.width, float (nonzero.getHeight()) / pixels.height));
        }
    }
    else
    {
        if (! integer (spec["columns"], 1, 8) || ! integer (spec["rows"], 1, 8)
            || ! integer (spec["frameCount"], 1, 32) || ! integer (spec["frameDurationMs"], 50, 1000)) return {};
        layer.columns = int (spec["columns"]);
        layer.rows = int (spec["rows"]);
        layer.frames = int (spec["frameCount"]);
        layer.duration = int (spec["frameDurationMs"]);
        if (layer.frames > layer.columns * layer.rows) return {};
        const auto previousBudget = budget;
        layer.image = decode (resource (folder, spec["file"]), 2048, 2048, 6, false, &budget);
        if (layer.image.getWidth() % layer.columns != 0 || layer.image.getHeight() % layer.rows != 0)
        {
            budget = previousBudget;
            return {};
        }
    }
    return layer;
}
}

File personalFolder()
{
    return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Studio/Environments");
}

std::vector<Entry> scan (const File& root)
{
    std::vector<Entry> entries;
    std::set<String> ids;
    if (root.isSymbolicLink()) return entries;
    auto folders = root.findChildFiles (File::findDirectories, false, "*.studioenv",
                                                    File::FollowSymlinks::no);
    folders.sort();
    for (const auto& folder : folders)
    {
        if (entries.size() == 128) break;
        if (folder.isSymbolicLink()) continue;
        var json;
        Entry entry;
        String error;
        if (manifest (folder, json, entry, error) && ids.insert (entry.id).second)
            entries.push_back (std::move (entry));
    }
    std::sort (entries.begin(), entries.end(), [] (const Entry& a, const Entry& b) { return a.id < b.id; });
    return entries;
}

Scene load (const File& folder)
{
    Scene result;
    var json;
    if (! packageTree (folder))
    {
        result.error = "Environment contains unsupported files or exceeds the package size limit.";
        return result;
    }
    if (! manifest (folder, json, result.entry, result.error)) return result;
    const auto* size = json["referenceSize"].getArray();
    if (size != nullptr && size->size() == 2 && integer ((*size)[0], 1, 4096) && integer ((*size)[1], 1, 2160))
        result.base = decode (resource (folder, json["background"]), int ((*size)[0]), int ((*size)[1]), -1, true);
    if (! result.base.isValid())
    {
        result.error = "Background is invalid or does not match its declared size.";
        return result;
    }
    if (json.hasProperty ("thumbnail"))
    {
        result.thumbnail = decode (resource (folder, json["thumbnail"]), 512, 512);
        if (! result.thumbnail.isValid()) Logger::writeToLog ("Studio environment: invalid thumbnail for " + result.entry.id);
    }
    if (! result.thumbnail.isValid()) result.thumbnail = smallPreview (result.base);
    int64 budget = maxAnimation;
    std::set<String> ids;
    bool hasVideo = false;
    for (const auto& spec : *json["layers"].getArray())
    {
        const auto id = spec["id"].toString();
        if (spec.isObject() && spec["id"].isString() && validId (id) && ids.insert (id).second)
        {
            auto layer = readLayer (spec, folder, result.base, budget);
            const bool video = layer.videoResource.isNotEmpty();
            if ((layer.image.isValid() || (video && ! hasVideo)) && ! layer.bounds.isEmpty())
            {
                hasVideo = hasVideo || video;
                result.layers.push_back (std::move (layer));
                continue;
            }
        }
        Logger::writeToLog ("Studio environment: skipped layer " + id + " in " + result.entry.id);
    }
    return result;
}

Scene install (const File& source, bool package, const File& root, const std::function<bool()>& cancelled)
{
    auto failure = [] (String error) { Scene result; result.error = std::move (error); return result; };
    if (cancelled && cancelled()) return failure ("Import cancelled.");
    if (root.createDirectory().failed() || root.isSymbolicLink()) return failure ("Cannot open the Environments folder.");
    InterProcessLock lock ("StudioLiveEnvironmentInstall");
    const InterProcessLock::ScopedLockType guard (lock);
    if (! guard.isLocked()) return failure ("Another environment import is running.");
    const auto existing = root.findChildFiles (File::findDirectories, false, "*.studioenv");
    if (existing.size() >= 128) return failure ("The personal environment library is full.");
    const auto token = Uuid().toString();
    const auto stage = root.getChildFile (".import-" + token);
    struct Cleanup
    {
        File file;
        ~Cleanup() { file.deleteRecursively (false); }
    } cleanup { stage };
    if (source.isSymbolicLink()) return failure ("The import source is a symbolic link.");
    if (package)
    {
        if (! source.hasFileExtension ("studioenv") || ! packageTree (source))
            return failure ("Could not copy a valid .studioenv directory.");
        std::error_code copyError;
        fs::copy (pathOf (source), pathOf (stage), fs::copy_options::recursive | fs::copy_options::copy_symlinks,
                  copyError);
        if (copyError) return failure ("Could not stage the environment package.");
    }
    else
    {
        const auto background = "Background" + source.getFileExtension();
        if (! source.hasFileExtension ("png;jpg;jpeg") || stage.createDirectory().failed()
            || source.getSize() <= 0 || source.getSize() > maxEncoded
            || ! source.copyFileTo (stage.getChildFile (background)))
            return failure ("Could not copy the selected JPEG or PNG.");
        const auto image = decode (stage.getChildFile (background), 4096, 2160);
        if (! image.isValid()) return failure ("The image is invalid or exceeds 4096 × 2160.");
        {
            FileOutputStream stream (stage.getChildFile ("Thumbnail.jpg"));
            if (! stream.openedOk() || ! JPEGImageFormat().writeImageToStream (smallPreview (image), stream))
                return failure ("Could not write the thumbnail.");
        }
        auto json = std::make_unique<DynamicObject>();
        json->setProperty ("schemaVersion", 1);
        json->setProperty ("id", "studio.personal." + token);
        json->setProperty ("name", source.getFileNameWithoutExtension().trim().substring (0, 128));
        json->setProperty ("background", background);
        json->setProperty ("thumbnail", "Thumbnail.jpg");
        json->setProperty ("referenceSize", Array<var> { image.getWidth(), image.getHeight() });
        json->setProperty ("layers", Array<var>());
        if (! stage.getChildFile ("manifest.json").replaceWithText (JSON::toString (var (json.release()))))
            return failure ("Could not write the environment manifest.");
    }
    auto scene = load (stage);
    if (! scene.base.isValid()) return scene;
    for (const auto& entry : scan (root))
        if (entry.id == scene.entry.id) return failure ("An environment with this ID is already installed.");
    const auto target = root.getChildFile (token + ".studioenv");
    if (target.exists()) return failure ("The destination already exists.");
    std::error_code error;
    if (cancelled && cancelled()) return failure ("Import cancelled.");
    fs::rename (pathOf (stage), pathOf (target), error);
    if (error) return failure ("Could not publish the environment.");
    scene.entry.folder = target;
    return scene;
}

namespace
{
Rectangle<float> mapLayer (const Image& base, Rectangle<int> crop, Rectangle<int> destination,
                           Rectangle<float> rect)
{
    const auto sx = float (destination.getWidth()) / crop.getWidth();
    const auto sy = float (destination.getHeight()) / crop.getHeight();
    return { destination.getX() + (rect.getX() * base.getWidth() - crop.getX()) * sx,
             destination.getY() + (rect.getY() * base.getHeight() - crop.getY()) * sy,
             rect.getWidth() * base.getWidth() * sx, rect.getHeight() * base.getHeight() * sy };
}
}

Rectangle<int> animatedArea (const Scene& scene, Rectangle<int> crop, Rectangle<int> destination)
{
    Rectangle<int> result;
    if (crop.isEmpty() || destination.isEmpty()) return result;
    for (const auto& layer : scene.layers)
        result = result.getUnion (mapLayer (scene.base, crop, destination, layer.bounds)
                                      .getSmallestIntegerContainer().expanded (1));
    return result.getIntersection (destination);
}

void draw (Graphics& g, const Scene& scene, Rectangle<int> crop, Rectangle<int> destination,
           double elapsedMs, int snowCap)
{
    if (crop.isEmpty() || destination.isEmpty()) return;
    const auto map = [&] (Rectangle<float> rect) { return mapLayer (scene.base, crop, destination, rect); };
    Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (destination);
    int snowRemaining = snowCap;
    for (const auto& layer : scene.layers)
    {
        const auto region = map (layer.bounds);
        if (! g.clipRegionIntersects (region.getSmallestIntegerContainer())) continue;
        if (layer.videoResource.isNotEmpty())
        {
            if (layer.image.isValid())
            {
                g.setOpacity (layer.opacity);
                g.drawImage (layer.image, region, RectanglePlacement::stretchToFit);
            }
            continue;
        }
        if (! layer.snow)
        {
            const int frame = int (std::fmod (elapsedMs / layer.duration, layer.frames));
            const int w = layer.image.getWidth() / layer.columns, h = layer.image.getHeight() / layer.rows;
            const auto target = region.getSmallestIntegerContainer();
            g.setOpacity (layer.opacity);
            g.drawImage (layer.image, target.getX(), target.getY(), target.getWidth(), target.getHeight(),
                         w * (frame % layer.columns), h * (frame / layer.columns), w, h);
            continue;
        }
        Graphics::ScopedSaveState maskState (g);
        g.reduceClipRegion (region.getSmallestIntegerContainer());
        const int count = jmin (snowRemaining, roundToInt (snowCap * layer.density));
        snowRemaining -= count;
        // All sizes are logical pixels, scaled with the Desk height. Use the
        // same integer crop as the background, including the AA footprint.
        Image::BitmapData mask (layer.image, Image::BitmapData::readOnly);
        const float sx = float (crop.getWidth()) / destination.getWidth();
        const float sy = float (crop.getHeight()) / destination.getHeight();
        const float scale = jlimit (0.65f, 2.0f, destination.getHeight() / 720.0f);
        const auto coverage = [&] (Point<float> p, float radius)
        {
            const auto left = int (std::floor (crop.getX() + (p.x - radius - 1.0f - destination.getX()) * sx));
            const auto right = int (std::ceil (crop.getX() + (p.x + radius + 1.0f - destination.getX()) * sx));
            const auto top = int (std::floor (crop.getY() + (p.y - radius - 1.0f - destination.getY()) * sy));
            const auto bottom = int (std::ceil (crop.getY() + (p.y + radius + 1.0f - destination.getY()) * sy));
            if (left < 0 || top < 0 || right >= mask.width || bottom >= mask.height) return 0.0f;
            // Bound per-particle work even for very small destination sizes.
            if (right - left > 64 || bottom - top > 64) return 0.0f;
            int value = 255;
            for (int y = top; y <= bottom; ++y)
                for (int x = left; x <= right; ++x)
                {
                    value = jmin (value, int (mask.getPixelColour (x, y).getRed()));
                    if (value == 0) return 0.0f;
                }
            return value / 255.0f;
        };
        Random random (layer.seed);
        const double seconds = elapsedMs * 0.001;
        const auto wrap = [] (double v) { return float (v - std::floor (v)); };
        for (int i = 0; i < count; ++i)
        {
            const float u = random.nextFloat();
            const float start = random.nextFloat();
            const float variation = 0.75f + 0.5f * random.nextFloat();
            const float phase = random.nextFloat() * MathConstants<float>::twoPi;
            // Interleave depths so even Eco mode retains a mix of sizes.
            const int depth = i % 5 < 2 ? 0 : (i % 5 < 4 ? 1 : 2);
            constexpr float radii[] { 0.85f, 1.45f, 2.35f };
            constexpr float speeds[] { 0.065f, 0.13f, 0.23f };
            constexpr float alphas[] { 0.55f, 0.78f, 0.88f };
            const double time = seconds * layer.speed;
            const float radius = radii[depth] * scale * variation;
            const float drift = wrap (u + time * (0.018 + 0.012 * depth)
                                      + 0.035 * std::sin (time * 0.9 + phase)
                                      - 0.035 * std::sin (phase));
            const float v = wrap (start + time * speeds[depth] * variation);
            const float x = layer.bounds.getX() + drift * layer.bounds.getWidth();
            const float y = layer.bounds.getY() + v * layer.bounds.getHeight();
            const auto point = map ({ x, y, 0, 0 }).getPosition();
            const float visible = coverage (point, radius);
            if (visible <= 0.0f) continue;
            const float alpha = alphas[depth] * visible * layer.opacity;
            if (depth == 2)
            {
                g.setColour (Colours::white.withAlpha (alpha * 0.22f));
                g.fillEllipse (point.x - radius, point.y - radius, 2 * radius, 2 * radius);
            }
            const float core = depth == 2 ? radius * 0.62f : radius;
            g.setColour (Colours::white.withAlpha (alpha));
            g.fillEllipse (point.x - core, point.y - core, 2 * core, 2 * core);
        }
    }
}
}
