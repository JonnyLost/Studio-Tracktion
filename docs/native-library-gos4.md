# GOS4.1 — native bank reader foundation

Base: accepted NL7.6.1 df07c4e. Separate development branch; no Unified merge.
The owner bank archive has product Orchestral Strings, 263 single-element
program registrations, 261 distinct full names. Two duplicate registrations
have identical source definitions, GUI and inherited bindings. The XML
contains literal <midi> and a bare ampersand followed by a space inside
attributes. Source files remain private and unmodified.

The opt-in gosStandard reader validates product, keeps ordered bank macros
and exact full-name identities without inventing a Standard/ prefix,
normalizes the observed bare ampersand, and coalesces only exact duplicate
registrations while counting their occurrences. Conflicting duplicates,
missing identities, unsupported element counts and non-SFZ paths fail.
Legacy and GPO5 profiles retain their existing rules. Synthetic regression
fixtures cover normalization, duplicate counting, conflicts and product
isolation. This is a foundation, not an enabled conversion workflow.

Next: extend native translator with a separate GOS receipt/profile and
sample path resolver, validate existing local WAVs (including float PCM)
and loop metadata, review unresolved includes and sampleless regions,
then translate and audition a small representative set before assembly.
No commercial source content is included in this commit.

## GOS4.2 — read-only WAV verification

The existing Garritan recovery decoder defaults to integer PCM and remains
unchanged in policy. GOS verification explicitly opts into RIFF format tag 3
with 32-bit IEEE floats, or the existing 16/24-bit integer mono/stereo formats.
Raw float inference, extensible/unknown formats and unsupported containers
remain rejected. All sample values are read in bounded buffers; NaN/Inf and
invalid RIFF layouts fail. Sample rate, channels, bit depth, frame count,
peak, and over-unity sample count are preserved/reported. Embedded smpl
metadata includes unity note, pitch fraction, loop type, inclusive frame
bounds, fraction and play count; malformed and out-of-range loops fail.
No audio is changed. The sampler currently clamps decoded values to +/-1,
so over-unity files must be reviewed before equivalence can be accepted.
Synthetic tests exercise integer and IEEE float inputs, non-44.1 kHz rates,
legacy isolation, loop metadata, malformed loops, truncation, nonfinite data,
and cancellation. Actual local GOS WAVs are not available to CI; the eight
trills remain pending local verification. The production GOS receipt,
file SHA-256 validation and translator hookup remain GOS4.3 work.

## GOS4.3 — standalone translation review path

Native translator now has an explicit standalone GOS input mode. Select the
installation root containing Banks/Standard/GOS.bank.xml and Instruments,
original GOS_Samples root, and a separate review output parent. The existing
GPO4/GPO5 receipt workflow remains unchanged. GOS uses ordered bank macros,
case-insensitive full relative path resolution, bounded nested includes, and
local original WAV verification on first reference (format, full signal scan,
loop evidence, SHA-256, stable size/time). No basename guessing or GPO-specific
repair assumptions. Unsupported loop types, nonzero fractions/play counts,
multiple loops and over-unity audio are conservatively blocked pending review.
Native SFZ preparation generates review-only .studiosampler candidates and
roundtrips them; missing/omitted regions block the program. Separate
STUDIO_GOS4_REPORT records source identities, duplicate registration counts,
verified WAV metadata, dependency hashes, candidate and blocked programs.
Existing assembly must not accept this review schema until a dedicated GOS
assembly profile exists. Source files are not copied or changed. UI selects
GOS path when the standalone bank exists; explicit review confirmation.
Synthetic fixture exercises duplicate registrations, case-resolved original
WAV, missing sample failure, native preset reopen. Owner real-library run,
unsupported opcodes, actual float playback and listening remain pending.

## GOS4.4 — expression and performance foundation

Local source audit: GOS includes separate envelope controller layouts
(CC20/21/22/23 and CC73/75/70/72), CC17 vibrato speed, virtual source 129
(channel pressure in the existing engine), source 131 (strike velocity),
CC104 crossfade-selection gates and CC103 stage controls. Existing native
modulation is reused; no controller remapping or global assumptions.
The GOS-only translator now accepts identical redundant singleton
keyswitch predicates, but rejects conflicting or broader combinations.
It retains authored set_cc values for primary and additional selection
gates until explicit per-channel MIDI arrives or controllers reset.
Schema 21 stores these optional gate defaults; older presets still use
existing schemas and defaults. Native balance law is a documented
approximation. No proprietary stage/legato or envelope-shape algorithm
is claimed equivalent. Existing CC1 musical-range behavior remains;
nonlinear source envelope shapes, proprietary stereo stage and actual
crossfade/legato response require owner comparison. Synthetic integration
and engine fixtures cover CC104 defaults, pressure vibrato and envelope
route persistence, per-channel explicit zero, reset, and invalid defaults.
Real GOS conversion and listening remain pending.

## GOS4.5 — representative pilot (owner validation pending)

The native translator UI now selects seven exact registered Standard-bank
programs: Violins 1 SusV, Violins 1 Trills Half, Violins 1 Trills Whole,
Basses Sus Lite Looped, Violins 1 Sul Tasto Alt 9, Full Strings Gentle 2,
and Violins and Cellos Rich. Both trill patches are included to exercise
all eight originally unsupported float WAVs. Basses Lite KS is an unregistered
SFZ in this archive and is deferred; the registered looped bass is substituted.
The pilot selects exact name and definition pairs in deterministic order and
rejects missing, duplicate or changed registrations. It writes a separate
GOS4.5 Pilot folder, a report with selected and total bank counts, explicit
pending-owner audition state, and candidate/blocked outcomes. UI results
include original names and exact native preset paths. No catalog registration,
assembly, copying or modification of the originals. The remaining programs
are not converted by the UI pilot. Nonzero note_offset and octave_offset are
blocked rather than silently ignored: Sul Tasto Alt 9 and Violins and Cellos
Rich are known to use these controls and require semantic translation before
acceptance. The pilot is a diagnostic gate, not a promise of seven playable
presets. Tests cover exact selection and existing GOS conversion fixtures.

Owner workflow: open Instrument Importer, GPO4 / GPO5 / GOS Native Translator,
select the installation containing Banks and Instruments, select original
GOS_Samples, choose a separate output parent, Generate pilot review presets.
Return Translation Report.xml even if programs are blocked. Open successful
.studiosampler candidates in the native Sampler preset loader and audition
against original GOS where available: pitch, key/velocity range, note-on/off,
CC1 sweep, pressure vibrato where supported, sustain/legato, stereo, loops and
repeat notes; test project save/reopen. No full-library approval yet.

### GOS4.5.1 — explicit library selection

Owner screenshot showed the GPO receipt chooser after GOS folder selection.
Replace automatic silent fallback with an explicit GOS pilot / GPO4-GPO5
choice before source selection. GOS checks the expected bank and Instruments
folder and reports the selected and expected paths if missing; it never asks
for a GPO receipt. GPO mode rejects an identified GOS bank. The existing
translation, sample verification, and pilot scope are unchanged. Exact cause
of the owner's missing detection is not yet confirmed on their Mac.

### GOS4.5.2 — offset review

GOS-only control note_offset and octave_offset shift mapped low/high/root together (octaves times twelve), retaining explicit transpose. Invalid or out-of-range mappings fail closed. Authored note-offset sequences retain all positions under a shared articulation counter, including unequal edge coverage; edge playback and counter behavior require ARIA comparison. This is a review approximation, not certified equivalence. GPO paths unchanged. Owner pilot must be rerun.

## GOS4.6 full Standard bank review

Choose GOS — full Standard bank in the native translator, then the installation root, original GOS_Samples root, and separate output parent. Generate full review presets (or strict mappings only). The existing full-bank translation path processes every distinct registered program; the seven-program pilot remains available. Reports retain per-program compatibility, verified recordings, blocked reasons, cancellation counts and pending-owner audition status. Full reviews remain unregistered; no sample assembly or fidelity certification is implied. The owner bank is expected to contain 261 distinct programs. Review the actual report before proceeding to GOS5.


## GOS7 / GOS8 — portable library and Studio registration

Use **Assemble GPO4 / GPO5 / GOS Library** in Instrument Importer.
Select the successful GOS4.6.4 Translation Report.xml beside its original
review presets, the original GOS_Samples directory, then an empty separate
parent folder. No conversion JSON is required. The accepted report contains
261 instruments, 13,765 regions, and 7,262 original recording paths.
Assembly verifies the bank identity, candidate checksums and WAV provenance,
including the eight IEEE float recordings, and rewrites only sample paths
and package identity for portable use. Each distinct original recording path
gets its own checksum-verified WAV file; content deduplication is deferred.
The original sources and review presets are not changed.

Register the resulting Garritan Orchestral Strings folder using **Add folder**
in Sample Library Manager. Studio's Instrument Browser has a dedicated
Garritan Orchestral Strings (GOS) source with the authored bank hierarchy.
Existing project relocation and sampler loading paths are used. The library
is explicitly pending musical review; no sampler DSP changes or ARIA fidelity
certification are included. GPO4/GPO5 retain their existing receipt and
content-deduplication workflows.
