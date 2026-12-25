## Decisions
Use the actual filesystem folder as the backing store. Persist the path, retaining the existing ID-based directory for ordinary spaces. Only temporarily hide a visible desktop folder while its drop is displayed. Stop on name collisions. Use the normal desktop position when available. Start the runtime directly and notify an open editor without saving drafts.

## Compatibility
Per-user classic context menu entries follow the latest launched editor and language. Older configurations require no migration. Existing file links remain valid when a folder already lives on the desktop.
