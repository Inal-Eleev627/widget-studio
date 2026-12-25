## Why
A fixed central grid leaves large unused areas on broad edges and cuts off potential rows in tapered shapes.

## What Changes
- Fit each row to the expanded water outline, using the requested icon size, captions, title and overflow indicator.
- Share the resulting positions between preview, renderer, interaction and keyboard navigation.

## Impact
- Affected specs: desktop-spaces
- Affected code: layout, Direct2D presentation, selection and saved icon positions.
