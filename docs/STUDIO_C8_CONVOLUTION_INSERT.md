# C8 — Studio Convolution native mixer insert
Base eb584de02bade4cbdc84ef85d2330f5b00a30780 (Unified after C3.2).
Dedicated feature/studio-convolution-acoustics-overnight, no merge.

Studio Convolution is a separately registered native stereo insert (studioConvolutionV1).
Audio/instrument track FX > Add Effect > Studio Convolution; group submix FX > Add Group Effect;
Master FX > Add Studio Convolution. Master menu deliberately exposes only this new effect.
Choose registered library room, Apply room / delay, or install the 16 original spaces if absent.
Each insert owns one Core and its own saved selection snapshot, pre-delay and mix/gain/width/bypass.
Default 25% wet. Controls are smoothed on render using the existing Core and atomic publication.
Room choice/pre-delay are stopped-only and checksum validated before graph rebuild; no live IR swaps
in C8. Undo/redo requests graph refresh; mismatched selection passes dry until prepared; explicit
Refresh / reload can rebuild while stopped. Missing, invalid, absent IR or unsupported mono buffer
passes dry, not the managed Stage wet-return behavior. Stereo first two channels only, no rack/clip.
Four-second IR cap + 250 ms pre-delay; conservative fixed tail hint. No new external audio.
IR and preparation allocations occur at graph lifecycle, not render; no wrapper allocation or I/O
in render. JUCE internal allocations not certified. Wrapper bytes shown in editor, exclude FFT/queue,
no per-instance complete memory attribution. Multiple inserts multiply convolution cost, prefer
shared returns for orchestras. No parameter automation lanes yet. Controls persist in plugin ValueTree.
Editor resolver keyed to project generation and plugin ID, guards busy/frozen/recording and deleted
tracks. Controls live during playback; room changes, library installation and undo/redo stopped only.
Tests use synthetic fixtures in hosted device: neutral, wet tail, bypass, zero mix, selection gate,
missing resource dry, live control publication, save/reopen, master dry/wet playback. Physical Mac tests and large-session
benchmark outstanding. C9 Workshop, real-world recordings and Ambience remain deferred.
