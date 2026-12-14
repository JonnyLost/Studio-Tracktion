// SPDX-License-Identifier: GPL-3.0-or-later
#include "../LiveEnvironment.h"
#include <iostream>
#include <stdexcept>

using namespace juce;
using namespace studio::live;

namespace
{
void require (bool condition, const char* message)
{
    if (! condition) throw std::runtime_error (message);
}

void write (const File& file, const Image& image)
{
    FileOutputStream stream (file);
    require (stream.openedOk() && PNGImageFormat().writeImageToStream (image, stream), "write PNG");
}
}

int main (int argc, char** argv)
{
    try
    {
        const auto root = File::getSpecialLocation (File::tempDirectory)
                              .getChildFile ("StudioLE1-" + Uuid().toString());
        struct Cleanup { File file; ~Cleanup() { file.deleteRecursively(); } } cleanup { root };
        require (root.createDirectory().wasOk(), "create fixture");
        Image background (Image::RGB, 40, 20, true);
        write (root.getChildFile ("base.png"), background);
        Image atlas (Image::ARGB, 4, 2, true);
        Graphics graphics (atlas);
        graphics.setColour (Colours::red);
        graphics.fillRect (0, 0, 2, 2);
        graphics.setColour (Colours::green);
        graphics.fillRect (2, 0, 2, 2);
        write (root.getChildFile ("atlas.png"), atlas);
        const auto manifest = root.getChildFile ("manifest.json");
        const String example = R"({
            "schemaVersion":1,"id":"test.scene","name":"Scene","background":"base.png",
            "referenceSize":[40,20],"layers":[
                {"id":"fire","type":"spriteLoop","file":"atlas.png","bounds":[0.25,0.25,0.5,0.5],
                 "columns":2,"rows":1,"frameCount":2,"frameDurationMs":100,"opacity":1},
                {"id":"future","type":"future"},
                {"id":"snow","type":"snow","mask":"missing.png","bounds":[0,0,1,1],
                 "seed":17,"density":1,"speed":1,"opacity":1}
            ]
        })";
        require (manifest.replaceWithText (example), "write manifest");
        auto scene = load (root);
        require (scene.base.isValid() && scene.layers.size() == 1, "valid sprite and skipped layers");
        const auto render = [&] (double elapsed)
        {
            Image target (Image::RGB, 20, 20, true);
            Graphics g (target);
            g.fillAll (Colours::black);
            draw (g, scene, { 10, 0, 20, 20 }, target.getBounds(), elapsed, 16);
            require (target.getPixelAt (0, 0) == Colours::black, "clip to sprite bounds");
            return target.getPixelAt (10, 10);
        };
        require (render (0) == Colours::red && render (100) == Colours::green
                 && render (200) == Colours::red, "atlas order and wrap");
        require (manifest.replaceWithText (example.replace ("base.png", "../base.png")), "write traversal");
        require (! load (root).base.isValid(), "reject traversal");
        require (manifest.replaceWithText (example.replace ("\"schemaVersion\":1", "\"schemaVersion\":2")), "write version");
        require (! load (root).base.isValid(), "reject version");
        require (manifest.replaceWithText (example.replace ("[40,20]", "[4000,2000]")), "write size");
        require (! load (root).base.isValid(), "reject mismatched dimensions");
        require (manifest.replaceWithText (example.replace ("\"frameCount\":2", "\"frameCount\":3")), "write invalid atlas");
        require (load (root).layers.empty() && load (root).base.isValid(), "static fallback");
       #if JUCE_LINUX || JUCE_MAC
        require (root.getChildFile ("base.png").createSymbolicLink (root.getChildFile ("link.png"), false), "create symlink");
        require (! load (root).base.isValid(), "reject symlinks in a package");
       #endif
        const auto imports = root.getChildFile ("library");
        auto source = root.getChildFile ("still.png");
        write (source, background);
        const auto installed = install (source, false, imports);
        require (installed.base.isValid() && installed.thumbnail.isValid(), "import a static background");
        require (source.deleteFile() && load (installed.entry.folder).base.isValid(), "installed copy is independent");
        require (scan (imports).size() == 1, "discover installed static background");
        write (source, background);
        int cancellationChecks = 0;
        require (! install (source, false, imports, [&] { return ++cancellationChecks == 2; }).base.isValid(),
                 "cancel after staging and before publication");
        require (scan (imports).size() == 1
                 && imports.findChildFiles (File::findDirectories, false, ".import-*").isEmpty(),
                 "cancelled import removes staging and preserves catalog");

        root.getChildFile ("link.png").deleteFile();
        // LE2.10: parse local video metadata without invoking any platform decoder.
        // Fake ftyp fixture intentionally only tests parser; AVFoundation rejects it.
        const unsigned char mp4Header[] { 0,0,0,16,'f','t','y','p','i','s','o','m',0,0,0,0 };
        require (root.getChildFile ("fire.mp4").replaceWithData (mp4Header, sizeof (mp4Header)), "write video fixture");
        const String videoManifest = R"({"schemaVersion":1,"id":"test.video","name":"Video",
            "background":"base.png","referenceSize":[40,20],"layers":[
            {"id":"fire","type":"videoLoop","file":"fire.mp4","bounds":[0,0,1,1],"opacity":1},
            {"id":"duplicate","type":"videoLoop","file":"fire.mp4","bounds":[0,0,1,1],"opacity":1},
            {"id":"escape","type":"videoLoop","file":"../fire.mp4","bounds":[0,0,1,1],"opacity":1}]})";
        require (manifest.replaceWithText (videoManifest), "write video manifest");
        const auto videoScene = load (root);
        require (videoScene.base.isValid() && videoScene.layers.size() == 1
                 && videoScene.layers.front().videoResource == "fire.mp4", "one local video layer only");
        Image fallback (Image::RGB, 40, 20, true);
        Graphics fallbackGraphics (fallback);
        fallbackGraphics.fillAll (Colours::black);
        draw (fallbackGraphics, videoScene, fallback.getBounds(), fallback.getBounds(), 100, 0);
        require (fallback.getPixelAt (20, 10) == Colours::black, "video without frame leaves static artwork");
        require (manifest.replaceWithText (videoManifest.replace ("fire.mp4", "missing.mp4")), "write missing video");
        require (load (root).base.isValid() && load (root).layers.empty(), "missing video falls back");

        // LE2.3: render a masked window with a narrow mullion, at a cropped
        // aspect ratio. Compare distinct times and require exact repeatability.
        Scene winter;
        winter.base = Image (Image::RGB, 640, 360, true);
        Layer snow;
        snow.snow = true;
        snow.bounds = { 0.1f, 0.1f, 0.8f, 0.8f };
        snow.density = snow.speed = snow.opacity = 1.0f;
        snow.seed = 1210;
        snow.image = Image (Image::RGB, 640, 360, true);
        {
            Graphics g (snow.image);
            g.fillAll (Colours::black);
            g.setColour (Colours::white);
            g.fillRect (64, 36, 255, 288);
            g.fillRect (321, 36, 255, 288);
        }
        winter.layers.push_back (snow);
        const Rectangle<int> crop (80, 0, 480, 360), dest (0, 0, 480, 360);
        const auto renderSnow = [&] (double ms, int cap)
        {
            Image frame (Image::RGB, dest.getWidth(), dest.getHeight(), true);
            Graphics g (frame);
            g.fillAll (Colours::black);
            draw (g, winter, crop, dest, ms, cap);
            return frame;
        };
        const auto a = renderSnow (600, 96), b = renderSnow (1600, 96);
        const auto repeat = renderSnow (600, 96), off = renderSnow (600, 0);
        int visibleA = 0, visibleB = 0, changed = 0;
        for (int y = 0; y < dest.getHeight(); ++y)
            for (int x = 0; x < dest.getWidth(); ++x)
            {
                const auto ca = a.getPixelAt (x, y), cb = b.getPixelAt (x, y);
                require (ca == repeat.getPixelAt (x, y), "snow deterministic at same time");
                require (off.getPixelAt (x, y) == Colours::black, "snow off draws nothing");
                if (ca != cb) ++changed;
                if (ca != Colours::black || cb != Colours::black)
                    require (snow.image.getPixelAt (x + crop.getX(), y).getRed() > 0,
                             "layered flakes stay within window including mullion");
                if (ca != Colours::black) ++visibleA;
                if (cb != Colours::black) ++visibleB;
            }
        require (visibleA > 0 && visibleB > 0 && changed > 0, "snow visibly moves");

        if (argc > 1)
        {
            const File fixture (String::fromUTF8 (argv[1]));
            const auto christmas = install (fixture, true, imports);
            require (christmas.base.getWidth() == 547 && christmas.base.getHeight() == 305
                     && christmas.layers.size() == 2, "import Christmas prototype with both layers");
            require (! install (fixture, true, imports).base.isValid(), "reject duplicate scene ID");
            require (scan (imports).size() == 2, "duplicate leaves catalog unchanged");
            require (imports.findChildFiles (File::findDirectories, false, ".import-*").isEmpty(),
                     "clean staging folders");
            auto snowfall = christmas;
            snowfall.layers.erase (snowfall.layers.begin());
            Image snowFrame (Image::RGB, 547, 305, true);
            Graphics snowGraphics (snowFrame);
            snowGraphics.fillAll (Colours::black);
            draw (snowGraphics, snowfall, snowFrame.getBounds(), snowFrame.getBounds(), 600, 48);
            int visible = 0;
            for (int y = 0; y < snowFrame.getHeight(); ++y)
                for (int x = 0; x < snowFrame.getWidth(); ++x)
                    if (snowFrame.getPixelAt (x, y) != Colours::black)
                    {
                        ++visible;
                        require (snowfall.layers.front().image.getPixelAt (x, y).getRed() > 0,
                                 "flake stays within the Christmas window mask");
                    }
            require (visible > 0, "Christmas snowfall rendered");
        }
        std::cout << "Live Environment manifest, import and renderer passed.\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
