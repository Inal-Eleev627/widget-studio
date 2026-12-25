## ADDED Requirements

### Requirement: Local icon placement
Dragging an icon within its own space SHALL edit layout without invoking a Shell transfer into its source folder. The saved position SHALL be used for drawing and hit testing.

#### Scenario: Move a shortcut left
- **WHEN** a user drops a shortcut on free water inside the source space
- **THEN** its position changes, the file remains untouched and the new position survives reload

#### Scenario: Return after leaving
- **WHEN** a drag crosses the edge and returns to its source
- **THEN** the source handles it locally and does not send the drop to its own folder
