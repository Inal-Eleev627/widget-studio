## MODIFIED Requirements

### Requirement: Turn a folder into a desktop space
The Explorer command SHALL move the folder into managed storage and create a default space with its name. The space SHALL retain the original path without a file inventory.

#### Scenario: Folder already on the desktop
- **WHEN** a desktop folder is converted
- **THEN** the source disappears and current files are discoverable in the space without hiding a desktop icon

#### Scenario: Folder outside the desktop
- **WHEN** the move and convert command is used
- **THEN** the widget appears on the desktop and its data stays on the source volume

#### Scenario: Disabling the space
- **WHEN** the space is hidden or the runtime closes
- **THEN** managed data stays in storage until an explicit restore

#### Scenario: Storage permission
- **WHEN** a volume has no storage directory
- **THEN** the app creates it locally, requests Shell approval after access denial, and leaves the source untouched if approval or creation fails

#### Scenario: Reuse a volume
- **WHEN** a second folder on the same volume becomes a space
- **THEN** it uses a separate directory under the same storage parent with no cross-volume copy

#### Scenario: Restore a folder
- **WHEN** the user restores the space from its context menu
- **THEN** current contents return to the original location or to a desktop folder for a manually created space and the space record is removed

#### Scenario: Conflict
- **WHEN** the destination already exists
- **THEN** the command leaves existing files and the space intact

## ADDED Requirements

### Requirement: Sort a space
Users SHALL be able to sort a space by name, size, type or modification time in either direction.

#### Scenario: Refresh a sorted space
- **WHEN** items arrive or the space reloads
- **THEN** the saved order applies to the current items without moving files
