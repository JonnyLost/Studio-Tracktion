# C10.1 — Adaptive Studio Interface candidate

Baseline eca648fe92942333d35a11c1def1c50cef369d1f (U2.1). No merges. Shared logical-point profiles and allocation in AppearanceMetrics.h. Side panel preferences stored as 100% logical units; transient allocations never write preferences. Keyboard gets a reservation before the production dock and a keyboard-accessible resize divider. Existing MIDI paths and library loading untouched. Existing saved scale remains manual; new profiles default automatic; text independent. Production-only deferred auto scale, not enabled in offscreen review fixtures. macOS peer handles backing scale.

## Test matrix
Nominal logical dimensions 920x500, 1280x720, 1366x768, 1440x900, 1920x1080, 2560x1440, 3840x2160; all 15 existing appearance/text combinations, side-panel combinations and keyboard allocation checked by AppearanceMetricsTests on Intel. Existing U2.1 UI and audio tests retained. Allocation tests are not physical monitor or visual acceptance. Before/after screenshots, full-screen/windowed Retina and monitor moves, audio playback while resizing, physical keyboard performance, NL5/ARIA/Obsidian/C3.2 acceptance and resize profiling remain required.

Known limitations: extreme manual magnification may still constrain panel contents; automatic overlay/drawer fallback, display-specific layout keys, window position restoration, expanded keyboard mode and fully adaptive internal editor layouts remain follow-up work. Compact keyboard is height-adaptive, no new MIDI logic. Automatic recommendations are based on logical window size, not display pixel count. Existing preference values are reused; previous panel widths recorded at non-100% scale may require adjustment/reset. No production acceptance or CI pass claimed until verified.

## Follow-up hardening

Keyboard Auto uses a compact default but a deliberate height is respected. Native View and non-Mac view menu offer Automatic/Compact/Standard/Expanded height presets. Layout budget reserves keyboard and arrangement before the lower workspace in Split/Compact. Automatic scale retries after pointer gestures. Real JUCE interface review adds nominal display matrix captures at default and largest text, plus resize timing lines; measured results require successful CI. Linux runs the pure metrics tests, and convolution checks are enabled for this branch. Physical monitor/window/Retina and live MIDI tests remain outstanding.

## Product-owner follow-up — compact magnification

December 8: reference 1366x768 still preferred; 720p and 1080p acceptable from initial visual feedback. Added 50% and 75% manual interface choices; Auto continues to recommend 100% or above. The text baseline is floored at 75% before applying Standard/Large/Extra Large, and text-related layout metrics use that same baseline. Miniature keyboard retains a 110-point minimum for its controls; absolute sizes are not a promise that every component is halved. New scale choices are persisted by the existing manual setting. The all-scale review grows from 45 to 63 size/text combinations and adds four reference-screen screenshots at 50/75% and standard/extra-large text. Physical validation remains required.
