## ADDED Requirements

### Requirement: Start widgets with Windows

Studio SHALL provide a global Start with Windows switch, enabled by default for the current Windows user.

#### Scenario: First normal editor launch

- **WHEN** a complete package opens the editor for the first time
- **THEN** Windows sign-in is configured to launch WidgetRuntime.exe without opening the editor
- **AND** subsequent launches from a moved package update the enabled command

#### Scenario: Change the preference

- **WHEN** the user switches startup off or on, including with no spaces
- **THEN** the change takes effect immediately without applying space edits
- **AND** reopening Studio preserves the choice

#### Scenario: Registration fails

- **WHEN** Windows rejects a change
- **THEN** Studio reports the failure and does not show the requested change as successful
