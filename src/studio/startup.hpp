#pragma once
#include <windows.h>

namespace studio {
bool valid_package();
enum class Startup { Open, Handled, InvalidPackage, Blocked, RuntimeFailed };

// Hold the startup lock until the new editor can receive activation messages.
class EditorStartup {
    HANDLE mutex = nullptr;
    bool owned = false;

  public:
    EditorStartup() = default;
    EditorStartup(const EditorStartup&) = delete;
    EditorStartup& operator=(const EditorStartup&) = delete;
    ~EditorStartup();
    Startup begin();
    void ready();
};
} // namespace studio
