# NL7.4.8.1 — release loading hint
Owner NL7.4.8 report: 506/507 review candidates, all 506 with zero
unavailable/omitted; Concert D 1584 playable/streamed, 639 omitted,
zero unavailable. Verified recording paths increased to 14009.
The exact source definition places hint_load_method=1 in the release
control block. It survives the review transformation and the importer's
generic hi* condition guard rejects all release regions. The report
lists hint_load_method as unsupported. No source sample replacement
or condition removal: classify only this exact value for reviewed
piano release regions as source loading metadata and retain native
bounded streaming. Other values fail and unknown hi* gates remain
blocked. Synthetic fixture now carries the actual loading preference,
with negative tests. Source hash gate, region inventory, release decay,
voice scope, loop boundaries and memory budgets unchanged.
Target remains 2223 playable regions, zero omitted/unavailable,
507/507 candidates. Actual owner translation and audition pending.

CI correction: the negative unknown-gate fixture must fail atomically,
not succeed as a partial import. Assert the incomplete-instrument error,
exact omission diagnostic, and unchanged prior instrument. The positive
release-hint import, preset roundtrip and invalid-hint refusal passed
before this assertion in both initial builds. Production code unchanged.
