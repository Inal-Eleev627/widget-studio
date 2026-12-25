## ADDED Requirements

### Requirement: Desktop icon sizing and navigation
The studio SHALL offer fixed icon sizing by default, desktop size presets and adaptive sizing. Overflow SHALL be reachable with the mouse wheel and indicated along the right edge.

#### Scenario: Overflow
- **WHEN** a user scrolls inside an expanded space
- **THEN** the visible grid, scrollbar and file actions target the same items

### Requirement: Precise appearance controls
The studio SHALL support bounded typed values and circular, square, triangular, diamond, pentagonal and hexagonal presets for both poses.

#### Scenario: Typed value
- **WHEN** the user commits a number outside a slider range
- **THEN** the nearest supported value becomes the new draft value

### Requirement: Localized controls
The applications SHALL show a branded icon and the studio SHALL place language selection next to Help.

#### Scenario: Language switch
- **WHEN** the user chooses English or Russian
- **THEN** the editor and running widget interface update without restarting or applying any drafts
