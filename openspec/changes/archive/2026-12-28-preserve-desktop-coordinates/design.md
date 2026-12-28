## Placement

Keep the serialized screen point separate from the fitted center. Track the primary role or secondary display name and its original bounds in memory while the runtime runs. Recompute from the saved point on display, work-area or DPI changes. Dragging and grid commands update the anchor after a successful save.

## Explorer

Listen for location events on the desktop host thread. Reconcile only child windows whose client origin actually moved, preserving the DirectComposition visual and sibling order.

## Limits

Monitor identity is session-local. A cold start uses the existing profile coordinates. Detached monitors keep the existing nearest-work-area fallback. No new settings or background polling.
