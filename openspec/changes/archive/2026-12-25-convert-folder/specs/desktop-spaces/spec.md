## ADDED Requirements

### Requirement: Turn a folder into a desktop space
The classic Explorer folder menu SHALL offer a localized command with the drop icon that activates a default space using the folder's name and contents.

#### Scenario: Folder already on the desktop
- **WHEN** the user converts a direct desktop child folder
- **THEN** its path stays unchanged and changes to its contents appear in the space

#### Scenario: Folder outside the desktop
- **WHEN** the user invokes the move and convert command
- **THEN** the folder moves onto the desktop without overwriting an existing folder and the drop uses that location

#### Scenario: Disabling the space
- **WHEN** the user hides or removes the converted space or exits the runtime normally
- **THEN** the previously visible folder becomes visible again and keeps its files
