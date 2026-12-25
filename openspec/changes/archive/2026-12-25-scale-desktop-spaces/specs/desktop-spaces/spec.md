## ADDED Requirements

### Requirement: Collections grow with their contents
Studio and the runtime SHALL support more than 16 spaces and more than 1024 items per space without a product count cap.

#### Scenario: Large folder and settings
- **WHEN** a user converts a seventeenth folder and scrolls past file 1024
- **THEN** the last item is reachable, selection spans viewports, and a save and reload preserves order and identity

#### Scenario: Invalid settings
- **WHEN** counts are invalid or the file is truncated
- **THEN** loading fails without allocating from the untrusted counts or replacing valid settings

### Requirement: Demand-driven resources
Rendering SHALL use the visible item range, bound icon cache and pending work, and release inactive resources.

#### Scenario: Scroll and close
- **WHEN** a user scrolls past the cache capacity and hides a space
- **THEN** the new viewport receives its own icons and the hidden space releases its composition layer

#### Scenario: Apply a single change
- **WHEN** an unrelated space changes
- **THEN** unaffected windows keep their selection and do not redraw
