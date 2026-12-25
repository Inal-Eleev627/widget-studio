## ADDED Requirements

### Requirement: Contour-based icon layout
The visible cells SHALL follow the expanded shape, with room for icons, captions, the rim, visible title and overflow indicator. Preview and desktop SHALL agree for equal logical dimensions.

#### Scenario: Wide lower rows
- **WHEN** a triangle contains enough files for multiple rows
- **THEN** lower rows use the increasing width without crossing the sloped edges

#### Scenario: Icon size and overflow
- **WHEN** icon size changes or the shape is edited
- **THEN** capacity is recalculated and scrolling starts only if the items cannot fit

#### Scenario: Access all items
- **WHEN** the user scrolls or navigates rows with different capacities
- **THEN** all files remain reachable and drawn centers match hit testing
