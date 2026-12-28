# HARPS2.1 translation review
HARPS2 actual local report: 24/37 candidates, 13 blocked, 11,813 playable regions, 1,017 verified paths. The next review retains the full 37-program bank and existing 1,124-recording receipt, with no reconversion or sampler engine change.

* Five Salvi definitions failed due to standalone dashes in two authored include files. Ignore only the exact separator in the matching local include scope, for the five audited entry fingerprints.
* Eight gliss definitions share an undefined CC7 amplitude curve (six previously reached this failure). Use a documented linear approximation, preserving source depth and smoothing. No claim of identical ARIA gain.
* Use existing compact streaming and preload planning for the blocked programs; in particular the Salvi 2 keyswitch preset exceeded the standard resident budget.
* Lyon & Healy KS's apparent mixed polyphony error was secondary to 185 regions with CC126=0 channel-mode gating. Retain all regions and the normal zero default; CC126 channel-mode switching is not emulated. Other gates and polyphony remain intact. Only the exact audited source template is eligible.

A standalone local parser/modulation audit completed all 37 programs after these changes. Runtime import, memory and audition must be validated on the owner's WAVs. The report is still review-only; assembly/registration must wait for successful local review.
