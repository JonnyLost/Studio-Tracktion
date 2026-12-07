# NL7.2 — GPO5 recovery inventory and exception review

## Verified handoff and dependency results

The four NL7.1 verification reports have matching SHA-256 fingerprints for the supplied conversion JSONs. Every positive verification row agrees on source path, destination path and both hashes. Each conversion reported the same 15,858 source paths. The 15,855 positive rows represent documented verification performed on the owner's Mac. The WAV bytes were not part of the handoff. The converted PCM dimensions agree with the four confirmed 44.1 kHz little-endian layouts. Expected WAV bytes, including the converter's RIFF headers and padding, total 12,462,142,682.

| Family | Discovered | Documented verified | Unresolved in its own batch |
| --- | ---: | ---: | ---: |
| 0001102c | 3,580 | 3,580 | 0 |
| 0002102c | 12,015 | 12,012 | 3 |
| 0001182c | 3 | 3 | 0 |
| 0002182c | 260 | 260 | 0 |

The provisional Standard source inventory contains 14,341 recording paths across the 507 programs. All match full relative paths in the discovered source inventory, with no missing paths or ambiguous case-folded matches. Of those, 14,338 have documented verification. All three unresolved recordings are required by **Percussion Accessories KS**. The other 1,517 discovered and verified paths are outside the provisional Standard dependency set. They may serve other scopes and should be retained. These results use the audit-only harp include interpretation, Concert D prefix expansion, and blank Full Organ 2 effect hypothesis. The authored piano macro was expanded without a placeholder in the reconciliation. The six sampleless choir attack records remain unresolved independently of recording availability.

All 3,282 accepted GPO4 Standard recording paths have the same WAV hashes in GPO5. Their 3,254 distinct WAV contents are candidates for eventual reuse with independent on-disk verification. Across the full GPO4 conversion manifest, all 3,303 source paths also match both reported hashes in GPO5, with 3,275 distinct shared WAV hashes across all paths. No cross-library linking or deletion was performed.

## Local recovery steps

1. Select the GPO5 profile, original Samples root and existing recovered WAV destination. **Consolidate Reports** accepts all four conversion JSONs and their four verification partners. Keep the original reports. The output identifies documented verification, unresolved or conflicting rows, profile provenance, and the raw input report fingerprints. Importing a report does not rehash the recordings. **Verify Conversion Report** on the consolidated JSON rechecks the actual source and output hashes without reconversion. A report with skipped records remains incomplete.
2. The current screening heuristics reject windows with low sample-to-sample continuity, silence/DC, or excessive clipping. An uncorrelated synthetic fixture reproduces the rejection. The actual three originals were unavailable for diagnosis. For each named percussion file in the original Perc Toys 2 folder, select 16-bit, stereo, 44,100 Hz, little endian, then choose **Review One Recording**. Check the reported frame count and duration against original-player playback or an independent reference. Audition the preview. If consistent with the verified layout, document the evidence and approve only that file. The exception is bound to the exact relative path, SHA-256 and PCM layout. It removes only the continuity-screening requirement. Container and layout checks, available SFZ frame bounds, source stability and non-overwriting publication still apply.
3. Verify each individual conversion JSON, then consolidate those pairs together with the eight original reports. This keeps the recovered files in place. If an existing destination disagrees, investigate or use a separate destination. A cancelled run leaves successfully published files available for checksum-based reuse. Keep the complete relative folder structure.
4. On the regular batch path, **Analyze** discovers filename families and counts. Select and audition each family you want to convert. The GPO4 and GPO5 layouts are proposals until approved for the current analysis. Previous family approvals are recorded locally by profile with timestamp and evidence, but a new analysis requires renewed audition. Unknown families can be investigated with manual layout or individual review. Explicitly excluded families appear outside the batch. The combined status shows overall and family progress.

## Body assets and Department 03 handoff

NL7.1 supplied no violin, viola, cello or bass body response bytes. The source references use a distinct ARIA convolver and a separate Bodys directory. Container, sample rate, channels, frame length, and amplitude cannot be established by extension or by those references alone. Use an independent source and destination for Bodys. The GPO5 profile inventories .pwav and can preserve a supported PCM RIFF file byte-for-byte under a WAV name. Unsupported containers remain reported. Do not apply the manual raw percussion exception to body files. Keep an untouched local copy of each response and record its header and hash.

For Department 03 review in NL7.3, verify the four native response files and ARIA routing on the owner's Intel MacBook. Compare mono/stereo transfer, predelay, polarity, amplitude and dry/wet topology using impulse and sustained-note tests. Keep response loading and partition preparation off the audio thread. A native partitioned convolver should share immutable kernels by verified identity, with independent per-instance channel history and no allocations in rendering. Characterize latency and cost against an identity impulse and original-player playback before exposing a default wet path. Preserve amplitude and time alignment. The handoff is architectural; actual response recovery and convolution behavior remain unverified.

The Studio sampler, existing GPO4 library, and Studio Unified are outside this branch's changes.
