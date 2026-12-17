# P1.2 — Orchestral Sampler Memory Management

Status: investigation checkpoint; no allocator fix implemented yet.
Base: fix/studio-p11-piano-fidelity @ a715aa1dcd6ba6df9881e4d0794357e56e4b93de.
Do not merge without product-owner authorization. Resume P1.1 after P1.2 acceptance.

## Physical failure
An approximately 20-instrument woodwind/brass template on a MacBook Pro (34.36 GiB physical RAM) reports "Sampler memory budget reached (256 MiB per instrument, 768 MiB shared PCM/cache pool)" while Studio's process footprint is approximately 1.14 GiB. Source: user acceptance screenshots Dec 16, 2026. Distinguish per-instrument failure from shared-pool exhaustion and memory accounting defects before raising limits.

## Source inspection
- SamplerEngine.h: maxBankBytes = 256 MiB; maxSampleBytes = 64 MiB.
- SamplerSharedPool.h: maxSharedSampleBytes = 768 MiB; SharedSamplePool::acquire checks estimate against remaining global limit and per-call bankBudget; weak sample entries are pruned in snapshot. Investigate reservation accounting, live references, duplicate recording identities, and atomicity of allocation.
- StudioSampler.cpp: readSample reports the combined budget error; callers compute maxBankBytes - sampleBytes(next). Instrument allocations include resident preload and cache. Diagnose each failure with requested, used, and available bytes.

## Implementation requirements
1. Add a deterministic regression fixture reproducing the failure with many distinct instruments and shared recordings. Report whether the per-instrument or shared budget is hit.
2. Preserve per-recording safety bounds, real-time safety and streaming guarantees. Keep allocator changes outside audio callbacks.
3. Replace fixed global 768 MiB ceiling with a bounded, pressure-aware policy based on actual system resources, including a conservative fallback for unknown memory availability and user-configurable caps where warranted. Preserve sensible Intel MacBook defaults.
4. Permit larger instruments only within validated per-instrument limits and global pressure constraints. Never use unlimited allocations or claim physical RAM equals freely available RAM.
5. Deduplicate immutable recording data across instances; account for cache/resident allocations accurately; reclaim resources after unload; prevent double counting and leaks.
6. Under pressure, degrade cache allocation conservatively, reclaim unused data and fail with precise actionable diagnostics instead of silent missing samples.
7. Regression-test GPO4/GPO5, SF2, standalone sampler, 20+ instruments, project save/reopen, source relocation, streaming P1, physical 1366x768 Resource Inspector, and low-memory scenarios. Run Intel macOS and Linux CI and verify packaged Intel app before delivery.
8. Keep P1.1 acoustic fidelity work intact and separate. No Unified merge without approval.

## Acceptance
Load the product owner's existing orchestral stress project without sample-unavailable errors; zero missing recordings, no new streaming underruns during defined musical workloads, stable memory on repeated load/unload, clear usage diagnostics, no regression of P1 streaming scheduler. Record real physical MacBook results; synthetic fixtures alone do not establish acceptance.
