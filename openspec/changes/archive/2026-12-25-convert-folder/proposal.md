## Why
A folder should become a drop directly from Explorer without copying its contents into a new collection.

## What Changes
- Register localized, per-user Explorer verbs with the Studio icon.
- Convert a desktop folder in place. Move a folder from elsewhere to the desktop before binding it.
- Reuse the existing folder while the drop is active, including normal Shell operations.

## Impact
- Affected specs: desktop-spaces
- Affected code: Explorer integration, configuration, editor and runtime
