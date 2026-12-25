## Context

The previous UI opened files on mouse-up, stored paths for every transfer and showed raw filenames.

## Decisions

Persist an opaque identifier per space. Resolve its storage relative to the user configuration. Keep the existing explicit reference command. Delegate transfer negotiation, collision handling and Shell verbs to Windows. Observe folder changes through Shell notifications. Keep selection in the runtime and present its state using the existing GPU renderer. Give a duplicate its own identifier and reference the current items without copying user data.

## Risks

Legacy links can point outside the managed directory. Avoid bulk migration and automatic deletion. Check native transfers only with temporary test fixtures. Keep filesystem state independent of editor cancellation.
