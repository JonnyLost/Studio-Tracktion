# NL7.0 — Personal Orchestra 5 preparation

Baseline is accepted GPO4 NL5 commit e9faf3f00a48274055eba8b8bb0b5eebf79321c5. The standalone converter was restored from the NL1.2 branch and extended. The Studio sampler, GPO4 translator, presets and library assembly code are unchanged.

## Archive inventory

All three ZIPs passed CRC validation. The bank archive contains one Standard bank and one Notation bank. The instrument archive contains 1,449 SFZ files including shared definitions and includes. The GUI archive has 75 XML files and 25 PNGs. No recording or impulse response bytes were supplied.

| Standard family as listed in the bank | Programs |
| --- | ---: |
| Woodwinds | 53 |
| Brass | 111 |
| Percussion | 19 |
| Harps | 11 |
| Keyboards | 8 |
| Pipe Organ | 15 |
| Solo Strings | 45 |
| Section Strings | 67 |
| Choir | 23 |
| Garritan Orchestral Strings | 155 |
| **Total** | **507** |

Every Standard program has one element and a distinct full display path and top-level definition. All resolve to 507 definitions and 30 directly referenced GUI files. Three definition references and two GUI references needed unique case-insensitive resolution. No case-colliding archive paths were found. There are 507 separate Notation entries, with seven missing direct GUI references in the supplied archives. Notation is outside the Standard inventory. Some GUI resource names referenced by XML were absent from the supplied GUI ZIP, including shared artwork and XML. Full vendor GUI rendering was outside this audit.

The GPO5 bank omits GPO4-style program IDs, leaves 190 category attributes blank and intersperses redefinitions of bank macros with program entries. A GPO5 profile should derive stable source IDs from the verified bank and unique full program name. Use the hierarchy when the category is blank. The audit applied preceding default declarations and element overrides in source order. Confirm scope against ARIA before making it the production interpreter.

## Recording and articulation audit

The shipped SFZ parser, supplied with bank context and case resolution, read 497 Standard programs and 47,099 regions referencing 11,684 distinct paths. Ten programs stopped at explicit parser errors.

A private audit-only pass increased the file and region ceilings, tried an ancestor-relative include fallback for three harp definitions, expanded the concert grand's authored macro prefix, and temporarily supplied a blank value for the unbound organ effect macro. This pass enumerated all 507 programs, **60,777 region records**, **60,771 sample-bearing references**, **14,341 distinct case-folded recording paths**, and **1,081 reached SFZ files**. It found **76 distinct authored keyswitch/group labels across 97 programs**. Labels include separate bow directions, auto alternation, mutes, trill intervals, pizzicato, tremolo, spiccato, choir vowels and percussion release rolls. Six attack regions in three choir programs had no effective sample in this reading. They remain unresolved. Do not discard them or manufacture audio. These figures are a dependency audit, with provisional expansion rules, and represent neither verified WAVs nor successful native translations.

| Filename family | Distinct required paths in the provisional Standard inventory |
| --- | ---: |
| `0001102c` | 3,353 |
| `0002102c` | 10,727 |
| `0001182c` | 3 |
| `0002182c` | 258 |

The labels match GPO4 syntactically. They provide no evidence of GPO5 bit depth, polarity, rate, channels, byte order, header size or codec. There are 3,183 normalized path matches against GPO4's 3,282 paths. Byte identity and provenance must be verified independently. GPO5 also references four separate `Bodys/*.pwav` impulse responses. These are violin, viola, cello and bass body assets, referenced by 52 SFZ files across the full archive. They are separate from the 14,341 sample paths, and the archive contains none of them.

## Compatibility priorities

The comparable effective-region inventory found 548 GPO5 opcode names against 289 in GPO4, including 267 GPO5-only names in the provisional audit. This is an opcode-name delta, not a count of unsupported behaviors. Studio already has native paths for standard mapping, tuning, loop and release zones, keyswitch ranges, multi-controller gates, scoped polyphony, split round robin, and a subset of pitch, LFO, envelope and EQ modulation. GPO5 value ranges and behavior still need to be validated through the actual importer.

| Area | Follow-up required before claiming native coverage |
| --- | --- |
| Parser and identity | Five programs reach the existing include traversal ceiling. Three harps need verified mixed include-root semantics. Concert D uses an authored prefix macro in sample filenames, which the current parser interprets as a single undefined macro. Full Organ 2 has an unbound effect macro under the audited Standard scope. Keep the effect unresolved until verified. |
| Instrument size | Custom Organ Console expands to 6,916 region records and Concert D to 2,223, above the existing 2,048-zone native ceiling. A larger or partitioned bank must retain all mappings, organ stops and pedal behavior. |
| GOS and choir | Audit dynamic envelopes and CC70–75, CC71 EQ, CC12 velocity response, CC104 gating, CC119 offsets and virtual controller 260 legato offsets. Native support varies by destination. Retain release triggers, alternate bows and overlapping layers. Resolve the six sampleless choir records. |
| Concert D and organ | Audit piano dynamic range, key/pedal behavior, sustain-resonance and release programming, CC256–259 and extended EG modulation. The organ console requires its stop controller combinations and large mapping to be validated together. |
| GUI and effects | Across all supplied GUI XMLs there are 66 distinct numeric parameter IDs, compared with 15 in GPO4. 51 are newly observed, including 256–261 and 2047. These identifiers can represent engine events or GUI parameters. Do not remap them to MIDI CCs by number. Retain unresolved body convolution alongside the existing ARIA EQ, Stage and saturation compatibility notes. |

## Converter and evidence collection

The same standalone Intel app provides GPO4, GPO5 and Custom profiles. GPO4 retains its four NL1.2 proposals and requires the existing audition approvals. GPO5 inventories the same filename classes without proposing layouts and reports body files when present under the selected root. It accepts a structurally valid supported PCM WAV header regardless of extension. Headerless body formats remain unsupported. The Custom profile allows controlled manual batches. No DSP settings or samples are migrated by this app.

1. On Intel macOS 14 or later, choose **Personal Orchestra 5**. Select the original Samples folder and a separate output folder. Run **Analyze** to inventory files and confirm the observed families. Optional standalone SFZ bounds use a sibling Instruments folder and report unresolved definitions. GPO5 bank/include-aware bounds belong to the later translator validation.
2. Obtain untouched originals and independently confirm container or raw layout before conversion. Start with an alto flute from `0001102c`, a stereo-labelled woodwind plus Concert D pedal-up/pedal-down and release recordings from `0002102c`, all three rare `0001182c` references (triangle long, triangle short and a violin), and a harp and an organ or string sample from `0002182c`. Include a new GOS articulation and a choir vowel or release even when their suffix matches the older library. Use known-good original-player pitch and duration or a trustworthy format reference. Investigate any alternate headers or divergent layouts as separate families.
3. For a confirmed raw layout, select its suffix and exact format, analyze, audition and approve that batch. The report identifies the chosen profile, raw family filter, discovered count, per-file outcome, PCM dimensions and source/output SHA-256. Keep all batch reports. An unselected, unresolved, malformed or unapproved item is recorded as skipped. A family batch by itself does not certify the complete Standard dependency inventory.
4. Use **Verify Conversion Report** against the same source and destination roots for a read-only hash comparison. The separate verification JSON records each outcome and the original report's checksum. A partial or cancelled report cannot produce complete verification.
5. Collect the four original body responses separately and identify their container and sample metadata locally. A valid WAV extraction still needs convolution transfer and A/B verification. Keep all commercial inputs, expanded file inventories, and reports private.

This milestone is preparation. Production conversion, native translation, assembly and musical acceptance remain separate. No Studio Unified merge is part of NL7.0.
