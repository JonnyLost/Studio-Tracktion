// SPDX-License-Identifier: GPL-3.0-only
// Standalone helper for trusted test documents in a private working directory.
// The client owns the directory and submits one request at a time.
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sys/stat.h>

import loia.core;
import loia.containers.seq;
import loia.mem;
import loia.text;
import engrave;
import engrave.fs;

namespace
{
constexpr loia::u64 maxInput = 8 * 1024 * 1024;
constexpr loia::u64 maxOutput = 24 * 1024 * 1024;

bool inputFits (const char* path)
{
    struct stat info {};
    return stat (path, &info) == 0 && S_ISREG (info.st_mode) && info.st_size > 0
        && static_cast<loia::u64> (info.st_size) <= maxInput;
}

bool number (const char* text, loia::u64& out)
{
    if (! text || *text < '0' || *text > '9') return false;
    char* end = nullptr;
    errno = 0;
    out = strtoull (text, &end, 10);
    return errno == 0 && *end == 0;
}

bool coordinate (const char* text, double& out)
{
    if (! text || ! *text) return false;
    char* end = nullptr;
    errno = 0;
    out = strtod (text, &end);
    return errno == 0 && *end == 0 && std::isfinite (out);
}

void printNote (const engrave::ElementInfo& note)
{
    const auto id = engrave::to_string (note.id);
    const auto& box = *note.box;
    printf ("1 OK %.*s %d %d %d %.6f %.6f %.6f %.6f\n", static_cast<int> (id.size()), id.data(),
            note.staff, note.voice, box.page, box.x, box.y, box.width, box.height);
}

bool write (const char* temp, const char* name, loia::Span<const loia::u8> bytes)
{
    return engrave::fs::write_file_bytes (temp, bytes) && rename (temp, name) == 0;
}

struct Service
{
    engrave::Engine& engine;
    loia::Optional<loia::Box<engrave::Document>> document;
    loia::u64 generation = 0;
    loia::Optional<engrave::QueryResult> hitGeometry;
    loia::u64 hitRevision = 0, hitStart = 0, hitCount = 0;

    const char* open (const char* path)
    {
        if (! inputFits (path)) return "input";
        auto opened = engine.open (loia::String (path).view());
        if (! opened) return "import";
        auto outline = (*opened)->outline();
        if (! outline) return "outline";
        document = loia::move (*opened);
        hitGeometry = loia::nullopt;
        ++generation;
        printf ("1 OK %llu %llu %zu %d\n", static_cast<unsigned long long> (generation),
                static_cast<unsigned long long> ((*document)->revision()),
                outline->parts.size(), outline->measure_count);
        return nullptr;
    }

    const char* run (char* verb, char* args)
    {
        if (strcmp (verb, "PING") == 0 && ! args) { puts ("1 OK engrave-service"); return nullptr; }
        if (strcmp (verb, "LOAD") == 0 && ! args) return open ("input.musicxml");
        if (strcmp (verb, "RESUME") == 0 && ! args) return open ("checkpoint.mscz");
        if (! document) return "no-document";
        auto& doc = **document;
        char* rest = nullptr;
        char* token = args ? strtok_r (args, " ", &rest) : nullptr;
        loia::u64 requested = 0, revision = 0;
        if (! token || ! number (token, requested) || ! number (strtok_r (nullptr, " ", &rest), revision))
            return "expected-generation-revision";
        token = strtok_r (nullptr, " ", &rest);
        if (requested != generation || revision != doc.revision()) return "stale";

        if (strcmp (verb, "FIRST") == 0 && ! token)
        {
            auto notes = doc.query ({ .types = loia::Vec<loia::String>::of ("Note"),
                                      .first_measure = 0, .measure_count = 1, .layout_boxes = true, .limit = 1 });
            if (! notes || notes->elements.empty() || ! notes->elements.front().box) return "query";
            printNote (notes->elements.front());
            return nullptr;
        }
        if (strcmp (verb, "HIT") == 0)
        {
            loia::u64 page = 0, start = 0, count = 0;
            double x = 0, y = 0;
            if (! number (token, page) || page > 1024
                || ! number (strtok_r (nullptr, " ", &rest), start) || start > static_cast<loia::u64> (std::numeric_limits<int>::max() - 8)
                || ! number (strtok_r (nullptr, " ", &rest), count) || count == 0 || count > 8
                || ! coordinate (strtok_r (nullptr, " ", &rest), x)
                || ! coordinate (strtok_r (nullptr, " ", &rest), y) || strtok_r (nullptr, " ", &rest))
                return "hit-arguments";
            if (! hitGeometry || hitRevision != revision || hitStart != start || hitCount != count)
            {
                auto notes = doc.query ({ .types = loia::Vec<loia::String>::of ("Note"),
                    .first_measure = static_cast<int> (start), .measure_count = static_cast<int> (count),
                    .layout_boxes = true });
                if (! notes) return "query";
                // Retain just one measure window and invalidate it on the next edit.
                hitGeometry = loia::move (*notes);
                hitRevision = revision;
                hitStart = start;
                hitCount = count;
            }
            const engrave::ElementInfo* hit = nullptr;
            double distance = 0;
            for (const auto& note : hitGeometry->elements)
            {
                if (! note.box) continue;
                const auto& box = *note.box;
                if (box.page != static_cast<int> (page) || x < box.x || x > box.x + box.width
                    || y < box.y || y > box.y + box.height || box.width <= 0 || box.height <= 0) continue;
                const double dx = (x - box.x) / box.width - 0.5;
                const double dy = (y - box.y) / box.height - 0.5;
                const double next = dx * dx + dy * dy;
                if (! hit || next < distance) { hit = &note; distance = next; }
            }
            if (hit) printNote (*hit);
            else puts ("1 OK NONE");
            return nullptr;
        }
        if (strcmp (verb, "PITCH") == 0)
        {
            engrave::Batch batch;
            for (; token; token = strtok_r (nullptr, " ", &rest))
            {
                if (batch.ops.size() >= 16) return "batch-size";
                auto id = engrave::element_id_from_string (loia::String (token).view());
                loia::u64 pitch = 0;
                if (! id || ! number (strtok_r (nullptr, " ", &rest), pitch) || pitch > 127) return "pitch";
                batch.ops.push_back (engrave::SetPitch { *id, static_cast<int> (pitch) });
            }
            if (batch.ops.empty()) return "empty-batch";
            auto edited = doc.edit (batch, engrave::EditOptions { .expected_revision = revision });
            if (! edited || edited->rejection || edited->applied != batch.ops.size()) return "atomic-edit";
            hitGeometry = loia::nullopt;
            printf ("1 OK %llu\n", static_cast<unsigned long long> (edited->revision));
            return nullptr;
        }
        if (strcmp (verb, "PAGE") == 0)
        {
            loia::u64 page = 0;
            if (! number (token, page) || page > 1024 || strtok_r (nullptr, " ", &rest)) return "page-index";
            auto svg = doc.render ({ .format = engrave::RenderFormat::SVG, .first_page = static_cast<int> (page),
                                     .last_page = static_cast<int> (page), .max_bytes = maxOutput });
            if (! svg || svg->pages.size() != 1 || ! write ("page.tmp", "page.svg", svg->pages.front().as_span()))
                return "render";
            printf ("1 OK %zu\n", svg->pages.front().size());
            return nullptr;
        }
        if (strcmp (verb, "BARS") == 0 && ! token)
        {
            auto bars = doc.positions (engrave::PositionKind::MEASURE, {}, { .max_bytes = maxOutput });
            if (! bars || bars->elements.empty()) return "geometry";
            const auto& first = bars->elements.front();
            printf ("1 OK %zu %d %.6f %.6f %.6f %.6f\n",
                    bars->elements.size(), first.page, first.x, first.y, first.sx, first.sy);
            return nullptr;
        }
        const bool save = strcmp (verb, "SAVE") == 0;
        if ((save || strcmp (verb, "XML") == 0) && ! token)
        {
            auto bytes = doc.export_score ({ .format = save ? engrave::Format::MSCZ : engrave::Format::MUSIC_XML,
                                            .capture = { .max_bytes = save ? maxInput : maxOutput } });
            if (! bytes || ! write ("export.tmp", save ? "checkpoint.mscz" : "score.musicxml", bytes->as_span()))
                return "export";
            printf ("1 OK %zu\n", bytes->size());
            return nullptr;
        }
        return "unknown-command";
    }
};
}

int main (int argc, char** argv)
{
    if (argc != 2) return 2;
    auto engine = engrave::Engine::create ({ .resources = argv[1] });
    if (! engine) return 3;
    Service service { **engine };
    char line[2048];
    while (fgets (line, sizeof line, stdin))
    {
        const auto size = strlen (line);
        if (size == 0 || line[size - 1] != '\n') return 4;
        line[size - 1] = 0;
        char* rest = nullptr;
        const char* version = strtok_r (line, " ", &rest);
        char* verb = strtok_r (nullptr, " ", &rest);
        if (! version || strcmp (version, "1") != 0 || ! verb) puts ("1 ERR protocol");
        else if (strcmp (verb, "QUIT") == 0) { puts ("1 OK"); return 0; }
        else if (const auto* issue = service.run (verb, rest && *rest ? rest : nullptr))
            printf ("1 ERR %s\n", issue);
        fflush (stdout);
    }
    return ferror (stdin) ? 5 : 0;
}
