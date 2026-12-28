## 1. Implementation
- [x] 1.1 Test and implement reversible parking and journal recovery in tests/windows/monitor_file_tests.cpp.
- [x] 1.2 Integrate temporary Drops, restore and folder notifications. Check delayed enumeration, restart, conflicts and exit in tests/windows/monitor_session_tests.cpp.
- [x] 1.3 Check idle writes, Release regressions and user guidance.

## Verification
All 24 CTest targets passed on Windows x64 Release. On the same 100-entry snapshot, 50 unconditional writes took 125.935 ms and 50 unchanged checks took 5.685 ms. The payload was 37,596 bytes. This measures snapshot persistence only. The session test uses simulated screens and Explorer enumeration with actual moves in temporary directories. Physical disconnect and a second writable volume remain unverified.
