#include "language.hpp"
#include "shell_ops.hpp"
#include <shlobj.h>
#include <shellapi.h>
#include <wrl/implements.h>
#include <algorithm>
#include <array>
#include <cwctype>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>

namespace studio::shell {
namespace {
using Microsoft::WRL::ComPtr;

struct PidlDeleter {
    using pointer = PIDLIST_ABSOLUTE;
    void operator()(pointer value) const noexcept { ILFree(value); }
};
using Pidl = std::unique_ptr<ITEMIDLIST, PidlDeleter>;

bool file_path(const std::wstring& path) {
    return !path.empty() && path.find(L'\0') == std::wstring::npos &&
           std::filesystem::path(path).is_absolute() &&
           GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

struct Selection {
    std::vector<Pidl> storage;
    std::vector<PCIDLIST_ABSOLUTE> ids;

    bool load(const Paths& paths) {
        if (paths.empty() || paths.size() > (std::numeric_limits<UINT>::max)())
            return false;
        storage.reserve(paths.size());
        ids.reserve(paths.size());
        for (const auto& path : paths) {
            if (!file_path(path))
                return false;
            PIDLIST_ABSOLUTE id = nullptr;
            const HRESULT result = SHParseDisplayName(path.c_str(), nullptr, &id, 0, nullptr);
            Pidl owned(id);
            if (FAILED(result) || !owned)
                return false;
            ids.push_back(owned.get());
            storage.push_back(std::move(owned));
        }
        return true;
    }
};

ComPtr<IShellItem> item(const std::wstring& path) {
    ComPtr<IShellItem> result;
    if (file_path(path))
        SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&result));
    return result;
}

ComPtr<IFileOperation> operation(HWND owner, bool recycling = false, bool permanent = false) {
    ComPtr<IFileOperation> result;
    if (FAILED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&result))))
        return {};
    DWORD flags = permanent ? FOF_WANTNUKEWARNING : FOF_ALLOWUNDO | FOFX_ADDUNDORECORD | FOF_WANTNUKEWARNING;
    if (recycling)
        flags |= FOFX_RECYCLEONDELETE;
    if (FAILED(result->SetOwnerWindow(owner)) || FAILED(result->SetOperationFlags(flags)))
        return {};
    return result;
}

bool perform(IFileOperation* operation) {
    if (!operation || FAILED(operation->PerformOperations()))
        return false;
    BOOL aborted = TRUE;
    return SUCCEEDED(operation->GetAnyOperationsAborted(&aborted)) && !aborted;
}

class DropSource final
    : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                          IDropSource> {
  public:
    explicit DropSource(DWORD button) noexcept : button_(button) {}
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escape, DWORD keys) override {
        if (escape)
            return DRAGDROP_S_CANCEL;
        return (keys & button_) == 0 ? DRAGDROP_S_DROP : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }

  private:
    DWORD button_;
};

bool set_effect(IDataObject* object, const wchar_t* name, DWORD effect) {
    const UINT format = RegisterClipboardFormatW(name);
    if (format == 0 || format > (std::numeric_limits<CLIPFORMAT>::max)())
        return false;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(effect));
    if (!memory)
        return false;
    void* bytes = GlobalLock(memory);
    if (!bytes) {
        GlobalFree(memory);
        return false;
    }
    *static_cast<DWORD*>(bytes) = effect;
    GlobalUnlock(memory);
    FORMATETC description{static_cast<CLIPFORMAT>(format), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    medium.tymed = TYMED_HGLOBAL;
    medium.hGlobal = memory;
    if (FAILED(object->SetData(&description, &medium, TRUE))) {
        GlobalFree(memory);
        return false;
    }
    return true;
}

DWORD preferred_effect(IDataObject* object) {
    const UINT format = RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT);
    if (format == 0 || format > (std::numeric_limits<CLIPFORMAT>::max)())
        return DROPEFFECT_COPY;
    FORMATETC description{static_cast<CLIPFORMAT>(format), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    DWORD effect = DROPEFFECT_COPY;
    if (SUCCEEDED(object->GetData(&description, &medium))) {
        if (medium.tymed == TYMED_HGLOBAL && GlobalSize(medium.hGlobal) >= sizeof(DWORD)) {
            const void* bytes = GlobalLock(medium.hGlobal);
            if (bytes) {
                effect = *static_cast<const DWORD*>(bytes);
                GlobalUnlock(medium.hGlobal);
            }
        }
        ReleaseStgMedium(&medium);
    }
    return (effect & DROPEFFECT_MOVE) != 0 ? DROPEFFECT_MOVE : DROPEFFECT_COPY;
}

bool drop(HWND owner, IDataObject* object, const std::filesystem::path& folder, DWORD requested) {
    auto target = folder_target(owner, folder);
    if (!object || !target)
        return false;
    const DWORD keys = requested == DROPEFFECT_LINK   ? MK_CONTROL | MK_SHIFT
                       : requested == DROPEFFECT_MOVE ? MK_SHIFT
                                                      : MK_CONTROL;
    POINT cursor{};
    GetCursorPos(&cursor);
    const POINTL point{cursor.x, cursor.y};
    DWORD effect = requested;
    if (FAILED(target->DragEnter(object, keys | MK_LBUTTON, point, &effect)))
        return false;
    if ((effect & requested) == 0) {
        target->DragLeave();
        return false;
    }
    effect = requested;
    // An optimized Shell move returns NONE so the source does not delete the file a second time.
    const auto hr = target->Drop(object, keys, point, &effect);
    return hr == S_OK &&
           ((effect & requested) != 0 || (requested == DROPEFFECT_MOVE && effect == DROPEFFECT_NONE));
}

ComPtr<IContextMenu> context_menu(HWND owner, const Paths& paths) {
    Selection selection;
    if (!selection.load(paths))
        return {};
    ComPtr<IShellFolder> parent;
    PCUITEMID_CHILD first = nullptr;
    if (FAILED(SHBindToParent(selection.ids.front(), IID_PPV_ARGS(&parent), &first)))
        return {};
    Pidl parent_id(ILCloneFull(selection.ids.front()));
    if (!parent_id || !ILRemoveLastID(parent_id.get()))
        return {};
    bool same_parent = true;
    for (const auto id : selection.ids) {
        Pidl other(ILCloneFull(id));
        if (!other || !ILRemoveLastID(other.get()) || !ILIsEqual(parent_id.get(), other.get())) {
            same_parent = false;
            break;
        }
    }
    std::vector<PCUITEMID_CHILD> children;
    children.reserve(selection.ids.size());
    for (const auto id : selection.ids)
        children.push_back(same_parent ? ILFindLastID(id) : id);
    if (!same_parent && FAILED(SHGetDesktopFolder(&parent)))
        return {};
    ComPtr<IContextMenu> result;
    parent->GetUIObjectOf(owner, static_cast<UINT>(children.size()), children.data(), IID_IContextMenu,
                          nullptr, reinterpret_cast<void**>(result.GetAddressOf()));
    return result;
}

struct MenuState {
    ComPtr<IContextMenu2> second;
    ComPtr<IContextMenu3> third;
};
thread_local MenuState active_menu;

struct ActiveMenu {
    MenuState previous;
    explicit ActiveMenu(IContextMenu* menu) : previous(std::move(active_menu)) {
        active_menu = {};
        menu->QueryInterface(IID_PPV_ARGS(&active_menu.second));
        menu->QueryInterface(IID_PPV_ARGS(&active_menu.third));
    }
    ~ActiveMenu() { active_menu = std::move(previous); }
};

bool invoke(HWND owner, IContextMenu* menu, LPCSTR verb, LPCWSTR wide_verb, POINT point) {
    CMINVOKECOMMANDINFOEX command{};
    command.cbSize = sizeof(command);
    command.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)
        command.fMask |= CMIC_MASK_SHIFT_DOWN;
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0)
        command.fMask |= CMIC_MASK_CONTROL_DOWN;
    command.hwnd = owner;
    command.lpVerb = verb;
    command.lpVerbW = wide_verb;
    command.nShow = SW_SHOWNORMAL;
    command.ptInvoke = point;
    return SUCCEEDED(menu->InvokeCommand(reinterpret_cast<LPCMINVOKECOMMANDINFO>(&command)));
}

bool filename(const std::wstring& name) {
    if (name.empty() || name == L"." || name == L".." || name.back() == L'.' || name.back() == L' ')
        return false;
    if (std::any_of(name.begin(), name.end(), [](wchar_t value) {
            return value < L' ' || std::wstring_view(L"<>:\"/\\|?*").find(value) != std::wstring_view::npos;
        }))
        return false;
    std::wstring base = name.substr(0, name.find(L'.'));
    while (!base.empty() && base.back() == L' ')
        base.pop_back();
    std::transform(base.begin(), base.end(), base.begin(),
                   [](wchar_t value) { return static_cast<wchar_t>(std::towupper(value)); });
    if (base == L"CON" || base == L"PRN" || base == L"AUX" || base == L"NUL" || base == L"CONIN$" ||
        base == L"CONOUT$")
        return false;
    return !(base.size() == 4 && (base.starts_with(L"COM") || base.starts_with(L"LPT")) &&
             ((base[3] >= L'1' && base[3] <= L'9') || base[3] == L'\u00b9' || base[3] == L'\u00b2' ||
              base[3] == L'\u00b3'));
}
} // namespace

ComPtr<IDropTarget> folder_target(HWND owner, const std::filesystem::path& folder) {
    const auto path = folder.wstring();
    if (!file_path(path) || (GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_DIRECTORY) == 0)
        return {};
    Selection selection;
    if (!selection.load({path}))
        return {};
    ComPtr<IShellFolder> parent;
    PCUITEMID_CHILD child = nullptr;
    if (FAILED(SHBindToParent(selection.ids.front(), IID_PPV_ARGS(&parent), &child)))
        return {};
    ComPtr<IDropTarget> result;
    parent->GetUIObjectOf(owner, 1, &child, IID_IDropTarget, nullptr,
                          reinterpret_cast<void**>(result.GetAddressOf()));
    return result;
}

ComPtr<IDataObject> data_object(const Paths& paths) {
    Selection selection;
    if (!selection.load(paths))
        return {};
    ComPtr<IShellItemArray> items;
    if (FAILED(SHCreateShellItemArrayFromIDLists(static_cast<UINT>(selection.ids.size()),
                                                 selection.ids.data(), &items)))
        return {};
    ComPtr<IDataObject> result;
    items->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&result));
    return result;
}

DWORD drag(HWND, const Paths& paths) {
    auto object = data_object(paths);
    if (!object)
        return DROPEFFECT_NONE;
    const DWORD button = (GetKeyState(VK_RBUTTON) & 0x8000) != 0 ? MK_RBUTTON : MK_LBUTTON;
    auto source = Microsoft::WRL::Make<DropSource>(button);
    if (!source)
        return DROPEFFECT_NONE;
    DWORD effect = DROPEFFECT_NONE;
    return DoDragDrop(object.Get(), source.Get(), DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK,
                      &effect) == DRAGDROP_S_DROP
               ? effect
               : DROPEFFECT_NONE;
}

bool clipboard(const Paths& paths, bool cut) {
    auto object = data_object(paths);
    if (!object ||
        !set_effect(object.Get(), CFSTR_PREFERREDDROPEFFECT, cut ? DROPEFFECT_MOVE : DROPEFFECT_COPY))
        return false;
    if (FAILED(OleSetClipboard(object.Get())))
        return false;
    // Materialize the native formats so Explorer can paste after this process exits.
    return SUCCEEDED(OleFlushClipboard());
}

bool paste(HWND owner, const std::filesystem::path& folder, bool as_link) {
    ComPtr<IDataObject> object;
    if (FAILED(OleGetClipboard(&object)))
        return false;
    const DWORD effect = as_link ? DROPEFFECT_LINK : preferred_effect(object.Get());
    return drop(owner, object.Get(), folder, effect);
}

bool rename(HWND owner, const std::wstring& path, const std::wstring& new_name) {
    if (!filename(new_name))
        return false;
    auto source = item(path);
    if (!source)
        return false;
    std::wstring name = new_name;
    const auto extension = std::filesystem::path(path).extension().wstring();
    if ((_wcsicmp(extension.c_str(), L".lnk") == 0 || _wcsicmp(extension.c_str(), L".url") == 0) &&
        (name.size() < extension.size() ||
         _wcsicmp(name.c_str() + name.size() - extension.size(), extension.c_str()) != 0)) {
        name += extension;
    }
    auto files = operation(owner);
    return files && SUCCEEDED(files->RenameItem(source.Get(), name.c_str(), nullptr)) && perform(files.Get());
}

bool remove(HWND owner, const Paths& paths, bool permanent) {
    if (paths.empty())
        return false;
    std::vector<ComPtr<IShellItem>> sources;
    sources.reserve(paths.size());
    for (const auto& path : paths) {
        auto source = item(path);
        if (!source)
            return false;
        sources.push_back(std::move(source));
    }
    if (!permanent && owner) {
        const auto label =
            paths.size() == 1 ? paths.front() : studio::ui::selected() + std::to_wstring(paths.size());
        const auto question = studio::ui::confirm_delete() + label + studio::ui::delete_warning();
        if (MessageBoxW(owner, question.c_str(), studio::ui::delete_files(),
                        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
            return false;
    }
    if (permanent && MessageBoxW(owner, studio::ui::permanent_question(), studio::ui::permanent_title(),
                                 MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return false;
    auto files = operation(owner, !permanent, permanent);
    if (!files)
        return false;
    for (const auto& source : sources) {
        if (FAILED(files->DeleteItem(source.Get(), nullptr)))
            return false;
    }
    return perform(files.Get());
}

bool context(HWND owner, const Paths& paths, POINT screen) {
    auto menu = context_menu(owner, paths);
    if (!menu)
        return false;
    HMENU popup = CreatePopupMenu();
    if (!popup)
        return false;
    ActiveMenu active(menu.Get());
    UINT flags = CMF_NORMAL | CMF_EXPLORE | CMF_CANRENAME;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)
        flags |= CMF_EXTENDEDVERBS;
    const HRESULT queried = menu->QueryContextMenu(popup, 0, 1, 0x7FFF, flags);
    if (FAILED(queried)) {
        DestroyMenu(popup);
        return false;
    }
    SetForegroundWindow(owner);
    const UINT selected = static_cast<UINT>(
        TrackPopupMenuEx(popup, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, owner, nullptr));
    DestroyMenu(popup);
    PostMessageW(owner, WM_NULL, 0, 0);
    if (selected == 0)
        return false;
    std::array<wchar_t, 256> verb{};
    if (SUCCEEDED(menu->GetCommandString(selected - 1, GCS_VERBW, nullptr,
                                         reinterpret_cast<LPSTR>(verb.data()),
                                         static_cast<UINT>(verb.size())))) {
        if (_wcsicmp(verb.data(), L"rename") == 0) {
            // Shell rename requires the owning view to open its inline editor.
            if (!owner)
                return false;
            return PostMessageW(owner, WM_KEYDOWN, VK_F2, 0) != FALSE;
        }
        if (_wcsicmp(verb.data(), L"delete") == 0) {
            return remove(owner, paths, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
        }
    }
    return invoke(owner, menu.Get(), MAKEINTRESOURCEA(selected - 1), MAKEINTRESOURCEW(selected - 1), screen);
}

std::wstring info_tip(const std::wstring& path) {
    auto file = item(std::filesystem::path(path).make_preferred().native());
    ComPtr<IQueryInfo> query;
    if (!file || FAILED(file->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(&query))))
        return {};
    PWSTR raw = nullptr;
    const auto hr = query->GetInfoTip(QITIPF_USESLOWTIP, &raw);
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> text(raw, CoTaskMemFree);
    return SUCCEEDED(hr) && text ? std::wstring(text.get()) : std::wstring{};
}

bool properties(HWND owner, const Paths& paths) {
    auto menu = context_menu(owner, paths);
    return menu && invoke(owner, menu.Get(), "properties", L"properties", POINT{});
}

bool menu_message(UINT message, WPARAM wparam, LPARAM lparam, LRESULT& result) {
    if (message != WM_INITMENUPOPUP && message != WM_DRAWITEM && message != WM_MEASUREITEM &&
        message != WM_MENUCHAR)
        return false;
    if ((message == WM_DRAWITEM || message == WM_MEASUREITEM) && wparam != 0)
        return false;
    if (active_menu.third && SUCCEEDED(active_menu.third->HandleMenuMsg2(message, wparam, lparam, &result)))
        return true;
    if (message != WM_MENUCHAR && active_menu.second &&
        SUCCEEDED(active_menu.second->HandleMenuMsg(message, wparam, lparam))) {
        result = 0;
        return true;
    }
    return false;
}

bool create_shortcuts(HWND owner, const Paths& paths, const std::filesystem::path& folder) {
    auto object = data_object(paths);
    return object && drop(owner, object.Get(), folder, DROPEFFECT_LINK);
}
} // namespace studio::shell
