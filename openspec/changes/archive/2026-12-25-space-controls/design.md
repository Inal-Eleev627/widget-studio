## Decisions
Size icons in monitor DIPs independently of the water, with an explicit adaptive mode. Derive a visible range and use the same positions for hit testing, navigation, marquee and rename. Keep scrolling transient. Clamp typed values through the same bounds as sliders. Generate preset radii so existing shape storage remains valid. Persist language independently of Apply, preserving user content.

## Risks
Test DPI changes, shallow shapes, tiny spaces, partial last rows, keyboard focus, malformed input, configuration round trips and language changes with live drafts.
