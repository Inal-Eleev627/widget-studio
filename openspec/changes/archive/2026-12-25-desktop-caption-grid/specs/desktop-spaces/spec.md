## ADDED Requirements

### Requirement: Collapsed desktop caption

Studio SHALL allow the collapsed name below the visible shape, independent of the expanded title and the desktop grid.

#### Scenario: Outside title

- **WHEN** a user switches from an internal title to a caption below the space
- **THEN** the preview and applied space show the styled name under its base and preserve the internal coordinates for later use

#### Scenario: Hidden title

- **WHEN** the user hides the title
- **THEN** no caption is visible or reserves space

### Requirement: Align collapsed spaces to desktop icons

A space SHALL offer persistent optional grid alignment through its desktop menu and Studio. Existing spaces SHALL initially remain free.

#### Scenario: Grid placement

- **WHEN** alignment is applied or an aligned space is released after dragging
- **THEN** the lowest point of the collapsed outline aligns with the nearest fitting desktop icon bottom center, using the midpoint of a flat edge

#### Scenario: Expand and return

- **WHEN** an aligned space expands near an edge and collapses again
- **THEN** it returns to the same aligned position and keeps its title in the work area
