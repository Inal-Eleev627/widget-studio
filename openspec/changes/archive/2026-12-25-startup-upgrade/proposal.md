## Why
A new portable release currently brings the previous editor to the front and leaves desktop widgets on the old runtime.

## What Changes
- Launching a newer editor upgrades running instances locally with normal close semantics.
- Preserve applied settings, user files and the choice to keep widgets stopped.

## Impact
- Affected specs: desktop-spaces
- Affected code: Windows executable resources, editor startup and runtime coordination.
