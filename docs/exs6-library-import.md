# EXS6 — Folder-wide native import
Based on the accepted EXS5 translator. No new sampler playback changes.

Open **Import Instruments → Import EXS Library**. Choose the EXS definitions folder
and the original recordings folder independently, then confirm. The worker
discovers nested .exs definitions and prepares one instrument at a time using
the existing sampler translator. Missing recordings and omitted zones block that
instrument, not the rest of the batch. Other compatibility notes are retained.
The recording index is lazy, reused across the batch, and capped at 100,000
entries; narrow the selected media folder if necessary. Absolute sample references
remain local and are not copied. No original files are changed.

Native presets retain the source hierarchy in Imported Instruments/EXS Libraries.
The browser includes them in Native Studio and All Instruments with an EXS source
filter. Folder-relative identities distinguish duplicate instrument names.
Rerunning the operation reuses matching presets and leaves edited or different
presets untouched. Cancel preserves completed presets. Read the compatibility
report via View Compatibility Report for per-instrument status and unresolved
samples. Install missing content through the original library before retrying.
No manual Garritan assembly step is required.

EXS support remains approximate for unsupported synthesis and modulation. Batch
conversion does not imply acoustic equivalence. The actual user library may be
incomplete or contain formats outside the verified EXS5 profiles.

Regression: synthetic EXS5 performance and EXS4 split instruments with the same
filename in different categories, one incomplete fixture, round-trip playback
mapping, source preservation, repeat import, destination overlap and cancellation.
