## Decisions

Register the quoted absolute path to the packaged WidgetRuntime.exe in the current user's Run key. Studio already validates the package. Runtime restores the desktop without opening an editor window.

Keep a first-run marker separate from the Run value. After initialization a missing entry means off. Refresh a registered path when launching Studio from a new location. Skip registration in tests, snapshots and Explorer commands.
