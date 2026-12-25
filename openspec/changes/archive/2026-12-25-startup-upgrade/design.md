## Context
Releases through 0.4.1 use stable window classes and executable names but lack version resources.

## Decisions
Compare numeric Windows file versions from the CMake project. Check the incoming package before closing older peers. Serialize editor startup. Respect the old editor's normal save prompt and wait for process exit before restarting an active runtime. Reuse the same configuration directory. Never force process termination or overwrite a running installation.

## Scope
No downloads, background checks, automatic startup or removal of older folders.
