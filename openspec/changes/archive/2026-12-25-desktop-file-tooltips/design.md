## Decisions

Use the existing desktop hit test for icons and captions. Share one lazy Win32 tooltip across the runtime, defer Shell work until the hover delay, and query on an STA worker. Reject results from superseded requests. The display name remains useful when the Shell has no details.

## Verification

Exercise real Shell metadata in core.shell and check hover, interruption and removal in windows.runtime. Verify native display and focus in windows.file_tooltip on a separate desktop. Measure idle rendering with WidgetRuntime --idle-test.
