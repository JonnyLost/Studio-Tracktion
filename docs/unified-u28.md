# Studio Unified U2.8 — Consolidation candidate

This candidate starts from the verified U2.7 commit c3225541b2ba3055369da511c47a0b2870778890. It does not replace or update U2.7.

## Incorporated source milestones
- Sampler Play effects / design: 32ec812a5fb31e47debeb34f94f9db8c87f0e337 (contains P1.1 piano fidelity a715aa1dcd6ba6df9881e4d0794357e56e4b93de, the native standalone/shared sampler work, hybrid, controller fades, native effects, velocity amount, mod-wheel depth, skins and effect-control bindings).
- Track automation A1: 474506b301b06f308e9fe4397e718ed2349cbb36.
- Instant Orchestra IO4: 1ecf8a8b4cd29dfb99e941379d7947f3abb2c966 (contains GOS7/8 87f4c70375a1e85af13bf06a6a05b0040e1c4313).

Native GPO4/5, GOS and Instant Orchestra share the library manager, not separate app runtimes. The merged converter retains the original source-profile validation, separate piano-envelope review mode and GOS pilot/full branches. GOS/IO source recordings are not deduplicated. Authored group controller defaults and P1.1 envelope shapes both read schema 21; the sampler's higher schemas retain those independent attributes when present. The added test combines GOS authored gate defaults with schema 31 mod-wheel volume. Do not reopen and resave this candidate's newly edited presets in prior departmental builds.

Previously integrated audio editor, live environments, acoustics, SoundFont and other U2.7 features remain in place. Experimental notation is excluded. No personal audio, artwork, or existing user projects are published. Cinematic Atelier artwork stays in the personal asset collection; use Sampler Play > Design wallpaper import on a copy of a preset. Existing full Play/Dock wallpaper behavior is retained. Individual artwork and reusable family artwork need manual assignment, and transport-specific wallpaper remains separate future work.

## Verification and acceptance
Local portable sampler engine, SFZ parser and streaming tests passed after reconciliation; full Intel and Linux application CI and baseline U2.7 supplemental workflows remain required. Mac hardware acceptance is separate.

1. Install the candidate beside U2.7. Open a scratch copy of a project. Check startup, transport, region editing, mixer and existing effects.
2. Verify registered GPO4/GPO5, GOS and Instant Orchestra libraries. Register already assembled native packages if needed; do not reconvert or alter them. Audition GOS and IO. Check sustained piano repeats and release/pedal behavior.
3. Test one copied violin instrument: PP/FF controller crossfade, CC1 volume depth, velocity volume amount, articulation switching, hybrid layer, effect rack and Play effect control. Save/reopen and check the dock and transport controls. Use a locally imported Atelier wallpaper in the full Play view.
4. Draw, record and replay volume/pan and supported effect automation. Verify undo, save/reopen, playback and export.
5. Test on the Intel MacBook and Mac mini before accepting the candidate as the everyday build.
