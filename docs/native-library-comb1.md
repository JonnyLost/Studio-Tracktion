# COMB1 — Concert and Marching Band 2 sample-conversion readiness

Baseline: verified JABB5 commit 9ac12001c57c79a46fbde333a143f73c0ef38c20. Separate COMB feature branch, no merge.

Owner-supplied Standard bank audit (SHA-256 527aa57cc0a30b2dbcc53342f64f8ac7f2c326881df85277d4b7b7b2a7d31ed3):
- 284 named programs, all one SFZ element. 282 numerical IDs, including two duplicated IDs; future translator should use unique Standard program names as the stable identifiers.
- 284 successful bank-aware parses, 16,933 effective regions, 2,573 distinct case-normalized sample paths. Maximum 251 regions/program.
- Raw literal inventory (including text not active after parsing): 16,948 sample references, 2,575 literal paths. No source recordings uploaded.
- Only two filename families: 0001102C and 0002102C. Candidate layouts are 16-bit 44.1 kHz little-endian mono and stereo, respectively. Suffix evidence is a proposal, not proof of audio format; separately audition/approve each family locally.
- Current direct modulation audit: 46 programs have out-of-range eq2_gain (1,923 affected regions); max relevant LFO count 4, envelopes 2, max successful translated routes 11. Retain source-specific EQ review for subsequent native translation.
- Notation bank has 284 alternative registrations; Standard is the initial translation scope.

## COMB1 converter
Adds COMB profile, isolates format approvals and receipt profile, rejects unknown automatic layouts. Existing independent manual review, short-file handling, source verification, WAV payload preservation and consolidation retained. No source media changes; no deduplication or stereo fold-down.

Mac workflow: choose local COMB sample folder and new COMB Converted destination; select Garritan Concert & Marching Band 2; enable headerless PCM and automatic proposals. Analyze, separately audition and approve mono/stereo; Convert All, then Verify Conversion Report. Retain JSON receipts and share report for next stage. Unknown/skipped files require review. Source installation and actual sample recordings have not been examined on the owner's Mac yet.
