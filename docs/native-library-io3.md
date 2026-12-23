# Instant Orchestra IO3 — native translation review

Use the native Garritan translator (GPO4 / GPO5 / Instant Orchestra choice).
Select the IO installation root containing Banks and Instruments, the converted
WAV root, the full 2322-recording IO conversion JSON, and a separate review
output parent. Keep the six approved individual conversion JSONs in the same
directory as the full receipt. The translator reconciles only missing rows,
rejects conflicts, verifies referenced WAV content and PCM against receipts,
and records individual receipt fingerprints in the report.

The audited Standard bank contains 259 programs; the local parser audit with
the IO-specific comment normalization yielded 14,441 regions and 2,156
referenced recording paths with no sampleless regions. The owner-supplied
receipt inventory covers every referenced path (2,322 total recordings).
These are parser and receipt results, not an audio fidelity or native runtime
acceptance claim. Review candidates are not registered library instruments.
Existing sampler DSP remains unchanged; unsupported programming is reported.
Deduplication is deferred. Audition against the source player remains pending.
