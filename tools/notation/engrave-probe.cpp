// SPDX-License-Identifier: GPL-3.0-only
// Standalone API experiment. Use a disposable Engrave tree, not the Studio ABI.
import loia.core;
import loia.containers.seq;
import loia.text;
import loia.sys;
import engrave;
import engrave.fs;

int main (int argc, char** argv)
{
    if (argc != 3) return 2;
    auto engine = engrave::Engine::create ({ .resources = argv[1] });
    if (! engine) return 3;
    auto doc = (*engine)->open (loia::String (argv[2]).view());
    if (! doc) return 4;
    auto& score = **doc;
    auto notes = score.query ({ .types = loia::Vec<loia::String>::of ("Note"), .limit = 1 });
    if (! notes || notes->elements.empty()) return 5;
    const auto original = score.revision();
    const auto first = notes->elements.front().id;
    const engrave::Batch change { .ops = loia::Vec<engrave::Op>::of (engrave::SetPitch { first, 67 }) };
    if (! score.edit (change, original) || score.revision() == original) return 6;
    if (score.edit (change, original)) return 7;
    const auto bars = score.positions (engrave::PositionKind::MEASURE);
    if (! bars || bars->elements.empty()) return 8;
    auto svg = score.render ({ .format = engrave::RenderFormat::SVG, .last_page = 0 });
    if (! svg || svg->pages.empty()) return 9;
    const auto xml = score.export_score ({ .format = engrave::Format::MUSIC_XML });
    if (! xml || ! (*engine)->open (xml->as_span())) return 10;
    if (! engrave::fs::write_file_bytes ("probe.musicxml", xml->as_span())) return 11;
    if (! engrave::fs::write_file_bytes ("probe.svg", svg->pages.front().as_span())) return 12;
    loia::println ("PASS revision {}, {} measures, {} SVG bytes, {} XML bytes", score.revision(),
                   bars->elements.size(), svg->pages.front().size(), xml->size());
    return 0;
}
