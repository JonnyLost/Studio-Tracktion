# Sampler control skins preview

Open a copy of an instrument in **Play → Design**, add or select a control, and choose a style and colour from the right inspector. Standard preserves the existing look; Ice Console, Machined Carbon and Frost Glass use the first set of six colours; Solid Crayon and Crayon Glass use nine bright colours. Faders can be horizontal or vertical. If the new shape fits, the orientation chooser rotates the bounds; use W/H to refine the layout. Button state comes from its existing keyswitch, and knobs and faders report their bound CC.

Pin a control to the desired surfaces, inspect the Full, Dock and Transport previews, apply, and use **Save As** on a scratch preset. Verify reopening, a held-note controller sweep, and triggering articulation buttons both from the UI and via MIDI. Full Studio is required for the real dock and transport; Standalone offers previews. A preset with styled or vertical controls uses schema 30, so keep an original to reopen in older builds.

The shared JUCE renderer uses the asset palette and visual shapes while drawing live indicators. No external art packages or sample uploads are required. The default Studio theme, non-designer sampler controls, and audio behaviour are unchanged.

For a practical violin check, use a blue glass vertical fader on CC1 and a solid button for a keyswitch already shown in Groups. Pin both to all three surfaces, hold a playable note, and confirm loudness or blend follows the same CC in all three views. Test the two controls again after closing and reopening the scratch preset.
