# JABB4 native review

Continues JABB3 (276 of 343 review candidates, 67 blocked) on the existing development branch.
No sample reconversion or library overwrite. JABB4 uses the same batch and individual receipts, user-owned definitions, and destination selection. Existing report schema is retained; revision and output-directory labels are JABB4.

New mappings are scoped to the audited JABB Standard bank and owner-approved review mode:
- Fast choke uses the existing 10 ms native fade; normal choke approximates the source static release duration. Timed choke stays unchanged.
- One shared deterministic pseudorandom draw per event is used across all three selection passes; complementary percussion random intervals stay exclusive. Close the audited six-decimal upper-endpoint gaps; schema 23 persists the bounds, and lower schemas reject them.
- Accept the observed CC1 depth 127, pressure amplitude depth 500, EQ gain through 27 dB and EQ frequency depth through 53 kHz. Native DSP retains its existing 4x amplitude ceiling and 24 dB EQ gain ceiling; the original route depths are stored and audible frequency bounds remain in effect. These are explicitly review approximations, not ARIA equivalence.
- Ambiguous curves, mixed ungrouped quotas and incompatible global/group voice limits remain blocked pending targeted follow-up rather than inventing source semantics.
- Regression tests cover parser bounds, random-layer exclusivity and schema 23 roundtrip/downgrade. Final source coverage and acoustic comparison require running on the owner's Mac.
