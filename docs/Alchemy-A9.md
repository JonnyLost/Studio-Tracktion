# Studio Alchemy A9 — local native preset conversion

1. In Obsidian use **Alchemy Library > Import Alchemy Library** if the recordings
   are not registered. The A8 importer copies only authorized WAV and AIFF
   audio to the shared Studio Alchemy recording folder, preserves subfolders,
   checks identical copies and does not alter source files.
2. In Obsidian use **Alchemy Library > Convert / Resume ACP Folder**. Select the
   entire local ACP preset directory (usually
   /Library/Application Support/Logic/Plug-In Settings/Alchemy), not the WAV
   folder. Select Convert / Resume.
3. The dialog shows completed, converted, reused, blocked and conflict counts.
   Cancel between presets; each complete native file is retained. Rerun the
   same source path to revalidate and reuse identical converted presets.
4. Open the Studio Instruments browser, select **Native Studio**, then
   **Alchemy (Native)** in the source filter. Choose a musical category or
   search for a preset / pack. Double-click to load Obsidian on the selected
   track, or add a new track. Select a suitable key range and audition.
5. A native preset is editable in Obsidian. Save changes under another name.
   Changing the original generated file or the source ACP results in a conflict
   on rerun; the batch tool does not overwrite those files. Move the changed
   preset aside manually if a fresh translation is desired.

The native presets and reports are under
~/Music/Studio/Instrument Library/Alchemy Presets, in a separate folder for
each selected source root. The directory hierarchy is retained; the source
root and relative path form the stable identity. The browser is refreshed
after conversion. A report lists rejected presets and conflicts with reasons.

A9 reuses the A8 validated approximation, including estimated direct/grain
playback. The installed count depends on current local files and registration.
It does not implement AAZ or spectral reconstruction, original effects,
performance pads, complete modulation or exact acoustic equivalence.
Sources are processed sequentially; maximum 2,048 ACPs per run, 2 MiB per
ACP / generated native preset. On reaching the limit, choose a smaller
subfolder. Recordings are not duplicated by conversion; no Apple content is
packaged or distributed. Keep reports, presets and recordings private.
