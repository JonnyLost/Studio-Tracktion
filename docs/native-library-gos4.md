# GOS4.1 — native bank reader foundation

Base: accepted NL7.6.1 df07c4e. Separate development branch; no Unified merge.
The owner bank archive has product Orchestral Strings, 263 single-element
program registrations, 261 distinct full names. Two duplicate registrations
have identical source definitions, GUI and inherited bindings. The XML
contains literal <midi> and a bare ampersand followed by a space inside
attributes. Source files remain private and unmodified.

The opt-in gosStandard reader validates product, keeps ordered bank macros
and exact full-name identities without inventing a Standard/ prefix,
normalizes the observed bare ampersand, and coalesces only exact duplicate
registrations while counting their occurrences. Conflicting duplicates,
missing identities, unsupported element counts and non-SFZ paths fail.
Legacy and GPO5 profiles retain their existing rules. Synthetic regression
fixtures cover normalization, duplicate counting, conflicts and product
isolation. This is a foundation, not an enabled conversion workflow.

Next: extend native translator with a separate GOS receipt/profile and
sample path resolver, validate existing local WAVs (including float PCM)
and loop metadata, review unresolved includes and sampleless regions,
then translate and audition a small representative set before assembly.
No commercial source content is included in this commit.
