## Decisions

Use the lowest visible contour point, or the midpoint of a flat base, as the bottom center of a desktop icon. Take spacing and sample positions from Explorer. If unavailable, use system metrics. Consider only positions that fit the work area, falling back to clamping on an axis without a valid cell.

Keep the upper drag handle. Snap after a drag, never on every pointer event. Keep the caption separate from water hit testing and the expanded layout. Use the same geometry for preview and runtime.
