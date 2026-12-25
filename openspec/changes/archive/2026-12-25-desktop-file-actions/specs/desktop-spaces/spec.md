## MODIFIED Requirements

### Requirement: Файлы

Each space SHALL store newly dropped files in a stable directory according to Windows Shell transfer semantics. Existing references and explicitly added references SHALL remain in place.

#### Scenario: Первая ссылка

- **WHEN** a user explicitly adds their first real reference
- **THEN** it replaces the sample items and survives a restart

#### Scenario: Explorer drop

- **WHEN** a user drags files to a space
- **THEN** the Shell negotiates move, copy or link using the source, destination and modifier keys

#### Scenario: Loading old configurations

- **WHEN** an existing configuration is opened
- **THEN** references remain at their original locations and real items use Windows display names

## ADDED Requirements

### Requirement: Desktop interaction

The runtime SHALL separate selection from activation and support keyboard, clipboard and context commands.

#### Scenario: Select then activate

- **WHEN** a file is clicked once
- **THEN** it is selected and only a double click or explicit open command activates it

### Requirement: Space management

Each space row SHALL expose rename, duplicate and delete commands.

#### Scenario: Duplicate a space

- **WHEN** a user duplicates a space
- **THEN** the new space has its own identity and position and inherits the appearance and item references of the original
