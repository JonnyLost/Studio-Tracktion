# NL7.4 — GPO5 Standard translation review entry point

Baseline: accepted NL7.3.9. No dependency, project-format or render-engine change.

- The existing GPO4 translation action now selects the GPO5 ordered bank profile
  only for a conversion inventory explicitly marked GPO5 and carrying the
  reconciled NL7.2 aggregate schema and matching recording count.
- Original Standard bank, full-path identities, scoped nested include fallback,
  the observed $B filename prefix, bounded controller offsets, and existing
  physical WAV SHA-256/PCM validation are wired to the established native
  preset writer. Missing definitions and unsupported programming are reported.
- New GPO5 candidates and XML reports have distinct identities and cannot be
  mistaken for GPO4 NL5 assembly inputs. Review candidates are not registered
  or represented as musically accepted. No original sample files are modified.
- GPO4 repair rules are not applied to GPO5.
- Local source audit: seven conversion/verification pairs matched by SHA-256;
  15,858 verified recording paths, 15,648 distinct WAV hashes, no conflicting
  format or checksum evidence. The reconciled JSON is owner-local, not committed.
  The actual WAVs must still be rechecked against their receipts.
- All 507 Standard programs' entry definitions and referenced GUI XML are
  present. Notation bank has nested XML comments and is not yet supported.
- Open gates: actual per-program translation, full sample closure, Full Organ 2
  effect macro, sampleless choir regions, virtual controllers, string body
  responses, dedicated instrument GUI control mapping and musical comparison.
  No proprietary files or actual native GPO5 outputs are published by this change.

Synthetic test extends the existing Garritan library suite with ordered GPO5
translation, entry-relative include fallback, filename prefix expansion,
verified media lookup, blocked program accounting, preset reopen, identity
and offset route persistence. Run normal Intel and Linux regressions before
owner use. No CI pass or hardware acceptance is implied by this commit.
