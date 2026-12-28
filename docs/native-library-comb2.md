# COMB2 — Standard native review

COMB1 owner conversion/verification receipts cover all 2,575 recordings (1,194 mono and 1,381 stereo). Two original conversion and two matching verification reports are required alongside the selected conversion JSON. Reconciliation matches verification SHA-256 to conversion bytes and each source/output/hash, rejects incomplete or conflicting rows, and validates family-specific 16-bit 44.1 kHz little-endian format. Translation checks actual referenced WAV size, format, length and checksum again. No source files are changed.

COMB Standard bank: Banks/1Standard/CMB_STD.bank.xml, 284 programs, 16,933 effective parsed regions and 2,573 referenced recordings. Use ordered macro inheritance and unique Standard program names rather than repeated numerical IDs. Notation excluded. Existing native sampler and bounds retained.

Review-only scoped EQ2: the inspected bank uses +26.0344 dB in 46 programs; preserve the authored preset value within the existing bounded runtime (24 dB playback maximum). Strict mode unchanged. This is a documented approximation requiring ARIA audition, not an acoustic fidelity claim. The reviewed bank also uses normal chokes and three rounded event-random gates; reuse existing bounded native approximations. Other unsupported programming remains blocked rather than silently omitted.

Workflow: open Studio COMB2, Import Instruments > Native Translator > GPO4/GPO5/IO/JABB/COMB; choose original folder containing Banks and Instruments, then COMB Converted, then the mono conversion receipt 1B530B37... (three matching JSON files alongside it), and a separate output parent. Generate review candidates. Return Translation Report.xml. This produces review presets, not an assembled or registered library.
