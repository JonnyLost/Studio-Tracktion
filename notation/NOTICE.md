# Studio Notation research build

Experimental evaluation only. No release approval. The attached Studio source archive includes the build scripts. See the repository LICENSE (GPLv3).

This build adapts OurTextScores' MuseScore 4.7.4 Qt-free engine (GPLv3), including its local data pack and JS worker. Studio changes the resource loader and supplies the editing UI and message bridge. No sample content is requested. The exact adapter and checksums are in stage.py.

- [OTS source including worker, patches, engine build scripts and pin](https://github.com/OurTextScores/OTS_WebEditor/tree/1511e516a8b23d282118b9884092aaa3added6a5)
- [MuseScore source](https://github.com/musescore/MuseScore/tree/v4.7.4) and [font sources and licenses](https://github.com/musescore/MuseScore/tree/v4.7.4/fonts)
- [Tracktion Engine](https://github.com/Tracktion/tracktion_engine/tree/c6293127cdc0a8488aea2ae0907f4709ee89c228) and [JUCE](https://github.com/juce-framework/JUCE/tree/7ff644f65d7daa1428c34b9738ebb5c449dc9172)
- The UI uses the unmodified Bravura Text font extracted from the verified OTS data pack, under the SIL Open Font License 1.1. The experiment includes the [font notice](Bravura-OFL.txt).
- Studio's existing dependency scripts, runtime notices and LGPL shared-library replacement requirements continue to apply.

Do not redistribute without complete corresponding source, third-party and font notices and compatibility review. These links identify inputs for research. They are not a substitute for that review or for supplying source.
