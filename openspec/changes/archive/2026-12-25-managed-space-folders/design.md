## Decisions
Use one directory move on the same volume, including hidden files and subfolders. Store the source path on the existing space record. Keep the previous live-folder format readable. Reject destination conflicts without merging. On failure keep a recoverable directory. Work under the existing configuration lock and reload by stable ID. A restored space must not return on a later editor save.

Sorting reads file metadata on list updates, never when drawing. Manual drag returns to user order. External references remain references.

Use the profile-local store on its volume and a shared WidgetStudio/Spaces parent on other volumes. Create missing directories on demand. Ask the Windows Shell to create a protected directory only after a permission error. Never request elevation for the entire editor. Existing desktop bindings remain readable until explicitly migrated. On restoration external references become shortcuts.
