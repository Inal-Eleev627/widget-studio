## Decisions
Use the existing checksum-protected atomic snapshot for write-ahead intents. Use one generated slot per object and restrict transfers to known desktop roots. Hold an open file handle during identity validation and non-replacing rename. Observe storage through Shell events. Finish placement only after Explorer sees the original again.

## Risks
Paths temporarily change, including shared desktop items. Never overwrite conflicts or fall back to copying. Keep ambiguous slots for recovery.
