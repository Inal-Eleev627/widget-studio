#include "startup.hpp"
#include "core/spaces.hpp"
#include <winver.h>
#include <cstdint>
#include <memory>
#include <optional>

namespace studio {
namespace {
namespace fs = std::filesystem;
using Version = std::uint64_t;
using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;

fs::path image_path(HANDLE process) {
    std::wstring path(32768, L'\0');
    DWORD length = static_cast<DWORD>(path.size());
    if (!QueryFullProcessImageNameW(process, 0, path.data(), &length))
        return {};
    path.resize(length);
    return path;
}

std::optional<Version> version(const fs::path& path, const wchar_t* expected) {
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (!size) {
        // Releases through 0.4.1 had icons but no VERSIONINFO.
        const DWORD error = GetLastError();
        if (error == ERROR_RESOURCE_TYPE_NOT_FOUND && !_wcsicmp(path.filename().c_str(), expected))
            return 0;
        return {};
    }
    std::vector<BYTE> data(size);
    void* info = nullptr;
    UINT length = 0;
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data()) ||
        !VerQueryValueW(data.data(), L"\\StringFileInfo\\040904B0\\OriginalFilename", &info, &length) ||
        !length || _wcsicmp(static_cast<const wchar_t*>(info), expected) ||
        !VerQueryValueW(data.data(), L"\\", &info, &length) || length < sizeof(VS_FIXEDFILEINFO))
        return {};
    const auto& file = *static_cast<const VS_FIXEDFILEINFO*>(info);
    if (file.dwSignature != VS_FFI_SIGNATURE)
        return {};
    return (static_cast<Version>(file.dwFileVersionMS) << 32) | file.dwFileVersionLS;
}

bool complete(const fs::path& folder, Version release) {
    if (version(folder / L"WidgetRuntime.exe", L"WidgetRuntime.exe") != release)
        return false;
    std::error_code error;
    for (auto asset : {L"lake.png", L"samples.png", L"water.lut", L"nebula.png", L"nebula-rest.png",
                       L"nebula-sky.png", L"nebula-emission.png", L"nebula-butterfly.png",
                       L"nebula-helix.png", L"nebula-catseye.png", L"nebula-hourglass.png",
                       L"nebula-crab.png", L"nova.png", L"eclipse.png"})
        if (!fs::file_size(folder / L"assets" / asset, error) || error)
            return false;
    return true;
}

// Only wait at startup when a runtime launch is expected. The old editor
// starts its runtime asynchronously when the user saves during WM_CLOSE.
bool runtime_ready() {
    const auto deadline = GetTickCount64() + 5000;
    do {
        if (FindWindowW(runtime_class, nullptr))
            return true;
        Sleep(25);
    } while (GetTickCount64() < deadline);
    return false;
}

struct Peer {
    HWND window;
    DWORD pid = 0;
    Handle process{nullptr, CloseHandle};
    std::optional<Version> release;
    explicit Peer(bool runtime) : window(FindWindowW(runtime ? runtime_class : studio_class, nullptr)) {
        if (!window || !GetWindowThreadProcessId(window, &pid))
            return;
        process.reset(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid));
        if (process)
            release =
                version(image_path(process.get()), runtime ? L"WidgetRuntime.exe" : L"WidgetStudio.exe");
    }

    bool valid() const { return !window || release.has_value(); }

    Startup activate() const {
        AllowSetForegroundWindow(pid);
        return PostMessageW(window, raise_message, 0, 0) ? Startup::Handled : Startup::Blocked;
    }

    Startup close(bool editor) const {
        DWORD owner = 0;
        if (!GetWindowThreadProcessId(window, &owner) || owner != pid || !IsWindowEnabled(window))
            return Startup::Blocked;
        if (editor)
            AllowSetForegroundWindow(pid);
        // Keep the normal save/discard/cancel dialog alive while the user is deciding.
        if (!SendMessageTimeoutW(window, WM_CLOSE, 0, 0, SMTO_ABORTIFHUNG | SMTO_NOTIMEOUTIFNOTHUNG, 5000,
                                 nullptr))
            return Startup::Blocked;
        if (editor && IsWindow(window))
            return activate();
        return WaitForSingleObject(process.get(), 5000) == WAIT_OBJECT_0 ? Startup::Open : Startup::Blocked;
    }
};
} // namespace

bool valid_package() {
    const auto path = image_path(GetCurrentProcess());
    const auto current = version(path, L"WidgetStudio.exe");
    return current && *current && complete(path.parent_path(), *current);
}

EditorStartup::~EditorStartup() { ready(); }

void EditorStartup::ready() {
    if (owned)
        ReleaseMutex(mutex);
    if (mutex)
        CloseHandle(mutex);
    owned = false;
    mutex = nullptr;
}

Startup EditorStartup::begin() {
    mutex = CreateMutexW(nullptr, FALSE, L"Local\\WidgetStudio.Editor.Startup");
    if (!mutex)
        return Startup::Blocked;
    const DWORD wait = WaitForSingleObject(mutex, 5000);
    owned = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
    if (!owned)
        return Startup::Blocked;
    const auto path = image_path(GetCurrentProcess());
    const auto current = version(path, L"WidgetStudio.exe");
    if (!current || !*current)
        return Startup::InvalidPackage;
    const Peer editor(false);
    if (!editor.valid())
        return Startup::Blocked;
    if (editor.window && *editor.release >= *current)
        return editor.activate();
    const Peer runtime(true);
    if (!runtime.valid())
        return Startup::Blocked;
    if (runtime.window && *runtime.release > *current)
        return runtime.activate();
    if (!complete(path.parent_path(), *current))
        return Startup::InvalidPackage;
    if (editor.window) {
        std::error_code error;
        const auto config = config_path();
        const auto before = fs::last_write_time(config, error);
        const auto result = editor.close(true);
        if (result != Startup::Open)
            return result;
        if (!runtime.window && fs::last_write_time(config, error) != before && !error && !runtime_ready())
            return Startup::RuntimeFailed;
    }
    // Applying a draft in the previous editor can also start its runtime.
    const Peer active(true);
    if (!active.valid())
        return Startup::Blocked;
    if (!active.window || *active.release == *current)
        return Startup::Open;
    if (*active.release > *current)
        return active.activate();
    if (active.close(false) != Startup::Open)
        return Startup::Blocked;
    if (!launch_peer(true) || !runtime_ready())
        return Startup::RuntimeFailed;
    return Peer(true).release == current ? Startup::Open : Startup::RuntimeFailed;
}
} // namespace studio
