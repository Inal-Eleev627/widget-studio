## ADDED Requirements

### Requirement: Upgrade running spaces on editor launch
A newer portable editor SHALL replace older running Widget Studio components without changing the saved configuration or starting previously stopped widgets.

#### Scenario: An older runtime is active
- **WHEN** a complete newer package is launched with or without the older editor open
- **THEN** the older runtime exits normally and one runtime from the new package resumes the applied spaces

#### Scenario: Old editor has pending changes
- **WHEN** the user cancels the normal close prompt
- **THEN** the editor and its runtime stay active and the new instance exits

#### Scenario: Repeat launch or older package
- **WHEN** the editor is already running at the same or a higher version
- **THEN** the existing editor is activated without restarting its widgets

#### Scenario: Missing replacement files
- **WHEN** the incoming runtime is missing or incompatible or required assets are absent
- **THEN** the upgrade fails before the older processes are closed
