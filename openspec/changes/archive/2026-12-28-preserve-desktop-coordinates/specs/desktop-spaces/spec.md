## ADDED Requirements

### Requirement: Stable positions on the primary display

The runtime SHALL preserve screen positions and input targets on an unchanged primary monitor when another monitor disconnects.

#### Scenario: Explorer moves its desktop after display notification

- **WHEN** the virtual desktop origin changes after the display notification
- **THEN** expanded and collapsed spaces on the unchanged primary display retain their screen positions and hit targets
- **AND** the runtime preserves stacking and does not write new positions to the profile

### Requirement: Reversible display fitting

The runtime SHALL fit a space to its current work area without replacing its saved center. Automatically placed spaces SHALL follow the primary work area.

#### Scenario: Temporarily reduce resolution or change scaling

- **WHEN** a resolution or DPI change constrains the space and the original settings are restored
- **THEN** the space returns to its previous position and size while retaining its open state
- **AND** applying unchanged settings while constrained keeps the same window

#### Scenario: A connected display changes origin

- **WHEN** a connected secondary monitor moves within the virtual screen
- **THEN** the runtime adjusts the requested center by the monitor origin change before fitting the space
