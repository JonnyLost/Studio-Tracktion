# Studio C9.1 acoustics

## Before and after

| C8/C9 | C9.1 |
| --- | --- |
| The Rooms page led with engine switches, materials, dimensions and decay-band trims. | Stage, Acoustic Space and Microphones have consistent navigation. Acoustic Space defaults to Composer view, with a searchable list, a space card and controls for the active engine. |
| The shared Stage return and Studio Convolution used similar language and different browsers. | Acoustic Space identifies the shared Stage return. Studio Convolution identifies itself as an independent mixer insert. Both use the recorded-space browser with categories, collections and an active-space indicator. |
| Applying a new insert space meant choosing the response and clicking Apply room / delay. | Choosing a response applies it while the transport is stopped. Changing pre-delay retains an explicit Set pre-delay action because it rebuilds the prepared convolution. Stage recorded spaces retain an explicit Use selected space action. |
| Factory installation and refresh occupied the main insert panel. | Library options contains installation, refresh, clearing and memory diagnostics. The IR Workshop remains one click away. |
| The Workshop placed every operation on one surface. | Import & inspect, Prepare, and Audition & register group the operations. Save & register remains a single transaction and requires permission for the derivative. |

## Local acceptance

1. Open a copy of your C8/C9 review project. In **Stage**, select or place an instrument and enable Stage audio. Open **Acoustic Space** from the Stage header.
2. In Composer view, search for Stone Cathedral and select it. Play the instrument and change reverb amount, decay, warmth and pre-delay. Use Bypass for a level comparison. Audition (+12 dB) temporarily raises the wet return while you play an instrument or the project. It does not generate a new sound.
3. In Engineer, try Algorithmic, Convolution and Hybrid with stopped transport. Use Library options to install or repair the existing Original Spaces if the browser is empty. In Designer, change dimensions or materials, apply, and check that the geometry and sound respond. Open Microphones and return to Acoustic Space.
4. On a separate track, add **Studio Convolution** from the Mixer’s effects controls. Stop transport and choose an acoustic space. Play the track, check input and output, adjust wet mix, gain, width and bypass. Stop to set pre-delay. Use undo and redo, then save the project and reopen it.
5. Open **IR Workshop**. Choose a local WAV or registered impulse, inspect the waveform, confirm the format and direct-sound treatment, and prepare it. Compare dry and wet, name the space, confirm permission and use Save & register. Refresh the insert library to see the new entry.
6. Check the Stage and insert at your normal text size, then with larger text. Check Compact navigation, Split, and Expanded. Use the dock menu when navigation wraps on a narrow header.

Recorded spaces retain their existing four-second preview limit and source verification. Stereo width, tonal damping and algorithmic quality controls are shown in Engineer for modeled reverb, whose DSP supports them. IR-backed spaces retain the captured decay and tonal character. The browser can filter favorites already recorded in metadata. Favorite editing remains a library-management task. Spaces without registered artwork use a perspective illustration.

The existing Intel Stage review workflow saves the screenshot matrix alongside its original Stage captures. Dedicated convolution-core CI exercises the original signal path. C9.1 does not alter DSP processing or the serialized acoustic schemas.
