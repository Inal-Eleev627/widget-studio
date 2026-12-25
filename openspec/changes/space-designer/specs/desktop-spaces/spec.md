## ADDED Requirements

### Requirement: Staged visual designer

The editor SHALL cache frames while resizing and edit only widget appearance. A new, changed or applied space SHALL have a distinct status. Changes SHALL reach the desktop only on Apply.

#### Scenario: Draft preview

- **WHEN** a user configures a new widget and moves the pointer through the preview
- **THEN** it expands and collapses in the editor without creating a desktop widget or modifying files

### Requirement: Independent poses

Each pose SHALL support independent size, outline and title styling. Users SHALL be able to choose a custom tint.

#### Scenario: Save appearance

- **WHEN** the user applies custom appearance
- **THEN** the runtime uses the configured geometry and caption settings for each pose and the same settings survive restart

### Requirement: Desktop positioning

The runtime SHALL provide a drag handle above the collapsed content and keep the expanded shape inside the monitor work area.

#### Scenario: Near a corner

- **WHEN** a collapsed space is placed against two edges and expands
- **THEN** it grows toward available space and returns to the saved collapsed position
