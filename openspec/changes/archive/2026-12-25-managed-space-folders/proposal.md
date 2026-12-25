## Why
A hidden desktop folder still occupies an Explorer slot. Users need reversible conversion and a choice of file order.

## What Changes
- Move the directory into managed storage, remembering its original path.
- Restore current contents from the space menu and remove the space record.
- Sort the live view by name, size, type or modification date.

## Impact
- Affected specs: desktop-spaces
- Affected code: storage, shell integration, runtime menu and editor reconciliation.
