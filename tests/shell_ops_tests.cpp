#include "core/shell_ops.hpp"
#include "core/spaces.hpp"
#include <shellapi.h>
#include <shlobj.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <system_error>
#include <utility>

namespace {
int failures = 0;
void check(bool value, const char* message) {
    std::cout << (value ? "PASS " : "FAIL ") << message << std::endl;
    if (!value) {
        std::cerr << message << '\n';
        ++failures;
    }
}

// Every operation and cleanup stays below a directory created by this process.
struct Sandbox {
    std::filesystem::path directory;
    Sandbox() {
        GUID id{};
        if (FAILED(CoCreateGuid(&id)))
            return;
        wchar_t text[40]{};
        if (StringFromGUID2(id, text, 40) == 0)
            return;
        auto candidate =
            std::filesystem::temp_directory_path() / (std::wstring(L"WidgetStudio-Shell-") + text);
        std::error_code error;
        if (std::filesystem::create_directory(candidate, error))
            directory = std::move(candidate);
    }
    ~Sandbox() {
        if (directory.empty())
            return;
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
    }
};

bool wait_for(const std::filesystem::path& path) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    do {
        if (std::filesystem::exists(path))
            return true;
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        MsgWaitForMultipleObjectsEx(0, nullptr, 20, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
}

bool drop(const studio::shell::Paths& paths, const std::filesystem::path& folder, DWORD keys,
          DWORD requested) {
    auto object = studio::shell::data_object(paths);
    auto target = studio::shell::folder_target(nullptr, folder);
    if (!object || !target)
        return false;
    POINTL point{};
    DWORD effect = requested;
    if (FAILED(target->DragEnter(object.Get(), keys | MK_LBUTTON, point, &effect)))
        return false;
    if ((effect & requested) == 0) {
        target->DragLeave();
        return false;
    }
    effect = requested;
    const auto hr = target->Drop(object.Get(), keys, point, &effect);
    std::cout << "Shell drop hr=" << hr << " effect=" << effect << std::endl;
    // Explorer can optimize a move by performing it and reporting NONE to the source.
    // Check both actual filesystem paths after each operation below.
    return hr == S_OK &&
           ((effect & requested) != 0 || (effect == DROPEFFECT_NONE && (requested & DROPEFFECT_MOVE)));
}
} // namespace

int main() {
    const HRESULT initialized = OleInitialize(nullptr);
    check(SUCCEEDED(initialized), "initialize OLE STA");
    if (FAILED(initialized))
        return 1;
    {
        Sandbox sandbox;
        check(!sandbox.directory.empty(), "create exclusive disposable sandbox");
        if (!sandbox.directory.empty()) {
            const auto source = sandbox.directory / L"source";
            const auto copied = sandbox.directory / L"copied";
            const auto moved = sandbox.directory / L"moved";
            const auto linked = sandbox.directory / L"linked";
            std::filesystem::create_directory(source);
            std::filesystem::create_directory(copied);
            std::filesystem::create_directory(moved);
            std::filesystem::create_directory(linked);
            const auto first = source / L"пример.txt";
            const auto second = source / L"second.txt";
            {
                std::ofstream output(first);
                output << "first sandbox payload";
            }
            {
                std::ofstream output(second);
                output << "second sandbox payload";
            }

            const auto details = studio::shell::info_tip(first.wstring());
            check(!details.empty() && details.find(L'\n') != std::wstring::npos,
                  "Windows supplies multiline info for a real Unicode file");
            check(studio::shell::info_tip((source / L"missing").wstring()).empty(),
                  "missing files have no Shell details");
            check(!studio::shell::data_object({}), "empty selection has no shell data object");
            check(!studio::shell::folder_target(nullptr, sandbox.directory / L"missing"),
                  "missing folder rejected");
            check(!std::filesystem::exists(sandbox.directory / L"missing"),
                  "target lookup never creates directories");
            check(!studio::shell::folder_target(nullptr, first), "regular file is not a folder target");
            auto object = studio::shell::data_object({first.wstring(), second.wstring()});
            check(object != nullptr, "native multiselection data object");
            if (object) {
                FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
                STGMEDIUM medium{};
                const HRESULT result = object->GetData(&format, &medium);
                check(SUCCEEDED(result), "Explorer-compatible CF_HDROP");
                if (SUCCEEDED(result)) {
                    check(DragQueryFileW(reinterpret_cast<HDROP>(medium.hGlobal), 0xFFFFFFFFU, nullptr, 0) ==
                              2,
                          "both selected paths exported");
                    ReleaseStgMedium(&medium);
                }
            }
            const auto plain = source / L"plain.txt";
            {
                std::ofstream out(plain);
                out << "same volume move";
            }
            check(drop({plain.wstring()}, moved, 0, DROPEFFECT_MOVE | DROPEFFECT_COPY | DROPEFFECT_LINK),
                  "default folder drop");
            check(wait_for(moved / plain.filename()) && !std::filesystem::exists(plain),
                  "same-volume drop defaults to move");
            check(drop({first.wstring(), second.wstring()}, copied, MK_CONTROL, DROPEFFECT_COPY),
                  "native folder copy drop");
            check(wait_for(copied / first.filename()) && wait_for(copied / second.filename()),
                  "copy creates both files");
            check(std::filesystem::exists(first) && std::filesystem::exists(second),
                  "copy preserves sources");
            check(drop({(copied / first.filename()).wstring()}, moved, MK_SHIFT, DROPEFFECT_MOVE),
                  "native folder move drop");
            check(wait_for(moved / first.filename()), "move creates destination");
            check(!std::filesystem::exists(copied / first.filename()), "move removes source copy");
            check(studio::shell::data_object({first.wstring(), (moved / first.filename()).wstring()}) !=
                      nullptr,
                  "native data object supports paths from different folders");
            check(studio::shell::create_shortcuts(nullptr, {first.wstring()}, linked),
                  "native shortcut drop");
            std::filesystem::path shortcut;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            do {
                for (const auto& entry : std::filesystem::directory_iterator(linked)) {
                    if (entry.path().extension() == L".lnk")
                        shortcut = entry.path();
                }
                if (!shortcut.empty())
                    break;
                MSG message{};
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
                    DispatchMessageW(&message);
                MsgWaitForMultipleObjectsEx(0, nullptr, 20, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            } while (std::chrono::steady_clock::now() < deadline);
            check(!shortcut.empty(), "shortcut created without moving original");
            if (!shortcut.empty()) {
                Microsoft::WRL::ComPtr<IShellLinkW> link;
                check(SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                                 IID_PPV_ARGS(&link))),
                      "create shortcut reader");
                if (link) {
                    Microsoft::WRL::ComPtr<IPersistFile> persisted;
                    check(SUCCEEDED(link.As(&persisted)), "query shortcut persistence");
                    if (persisted && SUCCEEDED(persisted->Load(shortcut.c_str(), STGM_READ))) {
                        wchar_t target[32768]{};
                        WIN32_FIND_DATAW found{};
                        std::error_code ec;
                        const auto hr = link->GetPath(target, 32768, &found, SLGP_RAWPATH);
                        check(hr == S_OK && std::filesystem::equivalent(target, first, ec),
                              "shortcut points to sandbox original");
                    } else {
                        check(false, "load native shortcut");
                    }
                }
                check(studio::shell::rename(nullptr, shortcut.wstring(), L"Новое имя"), "rename shortcut");
                check(std::filesystem::exists(linked / L"Новое имя.lnk"),
                      "hidden shortcut extension preserved");
                check(studio::display_name(linked / L"Новое имя.lnk") == L"Новое имя",
                      "Windows link caption");
            }
            check(studio::shell::rename(nullptr, second.wstring(), L"renamed.txt"), "native file rename");
            check(std::filesystem::exists(source / L"renamed.txt"), "rename changes own file");
            check(!studio::shell::rename(nullptr, first.wstring(), L"../escape.txt"),
                  "reject path traversal in rename");
            check(!studio::shell::rename(nullptr, first.wstring(), L"bad:name"),
                  "reject alternate data stream rename");
            check(!studio::shell::rename(nullptr, first.wstring(), L"NUL.txt"),
                  "reject reserved device filename");
            check(!studio::shell::rename(nullptr, first.wstring(), L"trailing."),
                  "reject ambiguous trailing dot");
            check(!studio::shell::remove(nullptr, {}), "empty delete has no side effects");
            LRESULT result = 123;
            check(!studio::shell::menu_message(WM_INITMENUPOPUP, 0, 0, result),
                  "no menu forwarding outside active menu");
            check(std::filesystem::exists(first), "original survives shell integration tests");
        }
    }
    OleUninitialize();
    return failures == 0 ? 0 : 1;
}
