# EXS17 — verified recording headers and Yamaha memory budget

Baseline EXS16: 584/595 installed or reused on the user's Mac. Erhu and Bluebird remain untouched.

The supplied local audio-header audit covers 196 recordings; all 17 previously blocked drum recordings exist, and their sample rate and channel count match their EXS definition. Thirteen have different frame counts, and four have authored trim ends beyond the recording length. EXS17 recognizes exactly these audited tuples: definition name, internal instrument name, source filename and source frame count, resolved local folder/name, actual frames/rate/channels, and the original non-looping zero-start region end. It adjusts the end to the actual recording end. For longer whole-file recordings this retains the full local recording, not the obsolete length. It does not assert acoustic identity from headers. Other mismatches, loops, split regions, and out-of-range trims remain rejected. Original media is referenced read-only. No silence or substitute recordings are fabricated.

Yamaha Grand Piano (internal PLANET 3 PIANO; 688 zones, 477 sources, eight groups) now opts into the existing persisted compact disk-streaming layout (4,096-frame pages, two-page preload and up to four cache pages). The 256 MiB instrument ceiling is unchanged. External cached samples must match the explicit layout, or be short enough to be resident. A worst-case nominal stereo sample allocation of 477 * 6 * 4096 * 8 bytes is approximately 89.4 MiB, before transient cache allocations and overhead. Actual Mac memory, streaming, sustain and polyphony still need testing.

Local definition audit: 595 definitions, 136,563 regions, 17 exact single-zone corrections, one matching compact piano. Pure parser tests exercise each correction and rejection of different lengths, rates, channels, folders, definitions, instruments, loop and trim variants.

Registration and audible fidelity must be checked on the user's Mac. This change does not emulate Logic's unsupported Flex/synthesis/modulation processing and does not establish that the revised recordings sound identical to the older EXS metadata.
