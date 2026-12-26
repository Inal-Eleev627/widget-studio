#include "core/spaces.hpp"
#include <windows.h>
#include <cstdio>
#include <filesystem>
#include <string>

namespace fs = std::filesystem;
namespace {
std::wstring desktop_name;
bool cancel_close = false;
LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_CLOSE && cancel_close) {
        cancel_close = false;
        return 0;
    }
    if (message == WM_DESTROY)
        PostQuitMessage(0);
    return DefWindowProcW(window, message, wp, lp);
}
int legacy_peer(const wchar_t* name) {
    cancel_close = !wcscmp(name, L"cancel");
    WNDCLASSW type{};
    type.lpfnWndProc = procedure;
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = !wcscmp(name, L"runtime") ? studio::runtime_class : studio::studio_class;
    if (!RegisterClassW(&type) || !CreateWindowW(type.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr,
                                                 nullptr, type.hInstance, nullptr))
        return 1;
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0)
        DispatchMessageW(&message);
    return 0;
}

struct Child {
    PROCESS_INFORMATION process{};
    HWND window{};
    bool start(const fs::path& path, const wchar_t* args, const wchar_t* type) {
        STARTUPINFOW info{sizeof(info)};
        info.lpDesktop = desktop_name.data();
        info.dwFlags = STARTF_USESHOWWINDOW;
        info.wShowWindow = SW_HIDE;
        std::wstring command = L"\"" + path.wstring() + L"\" " + args;
        if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                            nullptr, &info, &process))
            return false;
        for (int i = 0; i < 500; ++i) {
            HWND found = FindWindowW(type, nullptr);
            DWORD pid = 0;
            if (found && GetWindowThreadProcessId(found, &pid) && pid == process.dwProcessId) {
                window = found;
                return true;
            }
            if (WaitForSingleObject(process.hProcess, 10) != WAIT_TIMEOUT)
                break;
        }
        return false;
    }
    bool running() const { return WaitForSingleObject(process.hProcess, 0) == WAIT_TIMEOUT; }
    ~Child() {
        if (!process.hProcess)
            return;
        if (window && running()) {
            PostMessageW(window, WM_CLOSE, 0, 0);
            if (WaitForSingleObject(process.hProcess, 300) == WAIT_TIMEOUT)
                PostMessageW(window, WM_CLOSE, 0, 0);
            WaitForSingleObject(process.hProcess, 3000);
        }
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
};

bool launch_and_exit(const fs::path& editor, bool invalid = false) {
    STARTUPINFOW info{sizeof(info)};
    info.lpDesktop = desktop_name.data();
    info.dwFlags = STARTF_USESHOWWINDOW;
    info.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(editor.c_str(), nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &info,
                        &process))
        return false;
    for (int i = 0; i < 500 && WaitForSingleObject(process.hProcess, 10) == WAIT_TIMEOUT; ++i) {
        EnumThreadWindows(
            process.dwThreadId,
            [](HWND window, LPARAM) -> BOOL {
                wchar_t name[128]{};
                GetClassNameW(window, name, 128);
                if (!wcscmp(name, L"#32770"))
                    PostMessageW(window, WM_CLOSE, 0, 0);
                return TRUE;
            },
            0);
    }
    DWORD code = 0;
    bool ok = GetExitCodeProcess(process.hProcess, &code) && code == (invalid ? 6u : 0u);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return ok;
}

int check(const fs::path& editor, const fs::path& legacy) {
    Child oldEditor, oldRuntime;
    if (!oldEditor.start(legacy / L"WidgetStudio.exe", L"cancel", studio::studio_class) ||
        !oldRuntime.start(legacy / L"WidgetRuntime.exe", L"runtime", studio::runtime_class))
        return 2;
    const auto incomplete = legacy / L"incomplete";
    fs::create_directory(incomplete);
    fs::copy_file(editor, incomplete / L"WidgetStudio.exe");
    if (!launch_and_exit(incomplete / L"WidgetStudio.exe", true) || !oldEditor.running() ||
        !oldRuntime.running())
        return 3;
    fs::copy_file(legacy / L"WidgetRuntime.exe", incomplete / L"WidgetRuntime.exe");
    fs::copy(editor.parent_path() / L"assets", incomplete / L"assets", fs::copy_options::recursive);
    if (!launch_and_exit(incomplete / L"WidgetStudio.exe", true) || !oldEditor.running() ||
        !oldRuntime.running())
        return 8;
    fs::copy_file(editor.parent_path() / L"WidgetRuntime.exe", incomplete / L"WidgetRuntime.exe",
                  fs::copy_options::overwrite_existing);
    fs::remove(incomplete / L"assets" / L"nebula-rest.png");
    if (!launch_and_exit(incomplete / L"WidgetStudio.exe", true) || !oldEditor.running() ||
        !oldRuntime.running())
        return 10;
    fs::copy_file(editor.parent_path() / L"assets" / L"nebula-rest.png", incomplete / L"assets" / L"nebula-rest.png");
    for (auto asset : {L"nova.png", L"eclipse.png", L"nebula-butterfly.png", L"nebula-helix.png",
                       L"nebula-catseye.png", L"nebula-hourglass.png", L"nebula-crab.png"}) {
        fs::remove(incomplete / L"assets" / asset);
        if (!launch_and_exit(incomplete / L"WidgetStudio.exe", true) || !oldEditor.running() ||
            !oldRuntime.running())
            return 11;
        fs::copy_file(editor.parent_path() / L"assets" / asset, incomplete / L"assets" / asset);
    }
    fs::remove(incomplete / L"assets" / L"water.lut");
    if (!launch_and_exit(incomplete / L"WidgetStudio.exe", true) || !oldEditor.running() ||
        !oldRuntime.running())
        return 9;
    if (!launch_and_exit(editor) || !oldEditor.running() || !oldRuntime.running())
        return 4;
    // The first normal close was vetoed. A second one must now close the peer.
    PostMessageW(oldRuntime.window, WM_CLOSE, 0, 0);
    if (WaitForSingleObject(oldRuntime.process.hProcess, 3000) != WAIT_OBJECT_0)
        return 5;
    Child replacement;
    if (!replacement.start(editor, L"--no-folder-menu", studio::studio_class) || oldEditor.running() ||
        FindWindowW(studio::runtime_class, nullptr))
        return 6;
    if (!launch_and_exit(editor) || !replacement.running() ||
        FindWindowW(studio::studio_class, nullptr) != replacement.window)
        return 7;
    return 0;
}

int upgrade(const fs::path& editor, const fs::path& previous, const fs::path& legacy, bool with_editor) {
    Child oldEditor, oldRuntime, replacement;
    if ((with_editor && !oldEditor.start(previous / L"WidgetStudio.exe", L"editor", studio::studio_class)) ||
        !oldRuntime.start(legacy / L"WidgetRuntime.exe", L"runtime", studio::runtime_class))
        return 11;
    if (!replacement.start(editor, L"--no-folder-menu", studio::studio_class) || oldRuntime.running() ||
        (with_editor && oldEditor.running()))
        return 12;
    HWND runtime = nullptr;
    for (int i = 0; i < 250 && !runtime; ++i) {
        runtime = FindWindowW(studio::runtime_class, nullptr);
        if (!runtime)
            Sleep(20);
    }
    DWORD pid = 0;
    if (!runtime || !GetWindowThreadProcessId(runtime, &pid))
        return 13;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
    if (!process)
        return 14;
    std::wstring image(32768, L'\0');
    DWORD length = static_cast<DWORD>(image.size());
    const bool correct = QueryFullProcessImageNameW(process, 0, image.data(), &length) &&
                         fs::equivalent(image.c_str(), editor.parent_path() / L"WidgetRuntime.exe") &&
                         launch_and_exit(editor) && FindWindowW(studio::runtime_class, nullptr) == runtime;
    PostMessageW(runtime, WM_CLOSE, 0, 0);
    const bool stopped = WaitForSingleObject(process, 5000) == WAIT_OBJECT_0;
    CloseHandle(process);
    return correct && stopped ? 0 : 15;
}
} // namespace
int wmain(int argc, wchar_t** argv) {
    if (argc == 2 && (std::wstring(argv[1]) == L"cancel" || std::wstring(argv[1]) == L"runtime" ||
                      std::wstring(argv[1]) == L"editor"))
        return legacy_peer(argv[1]);
    const bool runtime_only = argc == 5 && std::wstring_view(argv[3]) == L"--upgrade-runtime";
    if (argc != 3 && argc != 4 && !runtime_only)
        return 1;
    desktop_name = L"StudioUpgradeTest-" + std::to_wstring(GetCurrentProcessId());
    auto original = GetThreadDesktop(GetCurrentThreadId());
    auto desktop = CreateDesktopW(desktop_name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop || !SetThreadDesktop(desktop))
        return 20;
    auto dir = fs::temp_directory_path() / (desktop_name + L"-" + std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(dir))
        return 21;
    fs::copy_file(argv[0], dir / L"WidgetStudio.exe");
    fs::copy_file(runtime_only ? argv[4] : argv[0], dir / L"WidgetRuntime.exe");
    const auto folder = dir / L"New package";
    fs::create_directory(folder);
    const auto editor = folder / L"WidgetStudio.exe";
    fs::copy_file(argv[1], editor);
    fs::copy_file(argv[2], folder / L"WidgetRuntime.exe");
    fs::copy(fs::path(argv[1]).parent_path() / L"assets", folder / L"assets", fs::copy_options::recursive);
    const fs::path previous = argc == 4 ? fs::path(argv[3]) : dir;
    int result = runtime_only ? 0 : check(editor, dir);
    if (!result && !runtime_only)
        result = upgrade(editor, previous, dir, true);
    if (!result)
        result = upgrade(editor, previous, dir, false);
    if (result)
        std::fprintf(stderr, "Startup scenario failed at step %d\n", result);
    std::error_code error;
    fs::remove_all(dir, error);
    SetThreadDesktop(original);
    CloseDesktop(desktop);
    return result;
}
