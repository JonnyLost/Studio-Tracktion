# IO4.1 — Instant Orchestra filter correction

The audited IO3.3 source has low-pass bases 77, 150 or 400 Hz; every one of the 14,441 regions has cutoff_cc25=22000, curve 1 and set_cc25=127. IO3.3 mapped only the base. IO4.1 uses the existing native filter and modulation table to restore the default and active CC25 sweep (14,403 regions); 38 already-full modulation programs retain the open default without dropping other routes. The native curve and filter response approximate ARIA and CC26 high-pass remains unsupported. No WAV files are changed.

Existing assembled IO3.3 factory presets are corrected in memory when loaded from their original package if the exact preset checksum and bank identity match Library.xml. Reload the instrument in Studio IO4.1; no translation, assembly or registration is required. Saved user-edited instruments and old projects are not silently altered. New translations use IO4.1 and the native assembly accepts both revisions.
