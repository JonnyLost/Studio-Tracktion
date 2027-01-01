# EXS16: Erhu and Bluebird Kit

EXS15 baseline: 582/595 registered on the user's Mac. No original recordings or previously registered presets are modified.

* Erhu: the 136-byte zone layout contains disjoint attack and sustain trims. The loop coordinates are in a virtual contiguous attack + sustain timeline. Convert them to the physical tail by subtracting the attack end and adding the physical tail start. Every one of 3,362 split regions fits its recorded bounds and all 507 source/group/root/tail-end cohorts agree exactly on physical loop endpoints. Retain all 6,083 mappings using the existing native split-stream engine and disjoint manual CC20 banks. Splice audio and performance still need auditioning.
* Bluebird Kit: all seven hi-hat openness groups have complete native keyboard/velocity coverage. Use manual CC4 selection for these groups; ordinary drums remain independent. Two unlinked zones on note 46 (group 13) overlap one available authored layer that covers their entire velocity ranges. Skip only those specifically corroborated unlinked zones, rather than guessing their file references. The 1,703 linked zones remain mapped; the exact absent recordings' performance is not reproduced.
* The other eleven blocked programs have unavailable media, not parser errors. Their files must be supplied locally or the missing layers handled separately.

Definition-only regression audit: 595/595 complete playable mappings under the above explicit approximations; installed status depends on actual recording access. Original sample recordings remain read-only.
