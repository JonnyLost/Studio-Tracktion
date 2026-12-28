# JABB5.1 final review pass

Owner JABB5 report: 340/343 candidates, 5,545 verified recordings, no unprocessed programs. The two remaining Fusion kit/cymbal definitions use a zero-amplitude attack, group 3/off_by 2, with fast choke mode. Accept that exact event shape within the existing audited JABB bank scope, retaining the source WAV and using the existing silent event runtime. Fast choke retains the native 10 ms approximation; normal choke behavior is unchanged.

The checksum-scoped Keyboard KS Comb has 879 regions and 399 distinct recordings. Using the local authored source inventory and conversion receipt frame/channel counts, estimated PCM + streaming cache allocation is 273.58 MiB with standard layout and 61.63 MiB with compact layout. There are no dynamic offsets in the combination. Use the already-supported compact layout and persist it in the preset, retaining the 256 MiB cap, authored mappings, sample data, and existing Accordion curve repair. No conversion or deduplication is required.

Regression checks: synthetic fast and normal silent choke import, compact page size and sample sharing, preset roundtrip. Existing engine tests cover channel-isolated silent choking. Full 343-program translation and musical comparison remain owner verification; estimate is not a device measurement.
