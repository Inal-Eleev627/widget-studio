## ADDED Requirements

### Requirement: Desktop file tooltips

An expanded space SHALL show a native Windows tooltip for a hovered file, folder or shortcut after the system delay. The tooltip SHALL include the full display name and any available Shell details without blocking input or changing selection.

#### Scenario: Truncated label

- **WHEN** the pointer rests on an item icon or caption
- **THEN** the complete display name appears even if the Shell supplies no additional information

#### Scenario: Hover ends

- **WHEN** the item changes, the view scrolls, an interaction begins or the pointer leaves
- **THEN** the old tooltip disappears and late metadata cannot be shown for a different item

#### Scenario: Empty area

- **WHEN** the pointer is over a collapsed space, empty background or sample item
- **THEN** no file tooltip is requested
