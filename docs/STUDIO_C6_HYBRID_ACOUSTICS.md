# C6 hybrid acoustics preview
C5 accepted on Intel MacBook: synthetic hall audible, Stage reopening and
project reopening preserved convolution; observed 9–11% total Studio CPU
in single-instrument screenshots, not a controlled benchmark.

Hybrid combines existing physical direct sound and position-dependent
first-order image-source reflections with a shared convolution late field.
Default handoff 80 ms, adjustable 40–180 ms, smoothstep amplitude window
centered on the handoff ±20 ms. IR samples and physical early tap gains
use complementary temporal weights. Mic reflections use excess path time
relative to each capsule's direct arrival. No per-path trim, time shift,
or normalization; original file and checksum unchanged. This is a
heuristic complementary timing window, not a measurement-based separation
of diffuse and discrete reflections. Imported responses must be wet-only
and time-aligned; pre-delay is additional tail delay. No usable tail is rejected.
Algorithmic mode and legacy C5 selection v1 preserved; v2 snapshots add
hybrid mode and handoff. One shared convolution processor, no parallel FDN.
Room mode toolbar; hide algorithmic draft selector and decay controls in IR
modes, distinguish Stage geometry, plot actual per-bin maximum absolute IR
amplitude across paths, after hybrid shaping where applicable. Cached by
selection snapshot, loaded off render thread, no waveform reads in callback.
Demo name uses ASCII and legacy generated name is corrected at display.
Room change still requires stopped transport; 4-second cap remains.
Directional per-source stereo send excitation and live tail-preserving
graph switching remain outstanding; current sends retain depth-dependent
gain and original stereo. No new measured factory recordings.

The last IR snapshot is remembered when returning to Algorithmic, permitting
stopped-transport A/B comparisons without searching the library again. Pure
convolution hides material and early-reflection controls that do not affect it.
