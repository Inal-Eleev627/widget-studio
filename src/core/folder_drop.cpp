#include "folder_drop.hpp"
#include "shell_ops.hpp"
#include <shlobj.h>
#include <wrl/client.h>
#include <utility>
namespace studio {
void FolderWatch::reset() {
    if (cookie)
        SHChangeNotifyDeregister(cookie);
    cookie = 0;
    id.clear();
}
void FolderWatch::watch(HWND window, const Space& space) {
    if (cookie && id == space.id)
        return;
    reset();
    const auto path = space_folder(space);
    if (!window || path.empty())
        return;
    auto* pidl = ILCreateFromPathW(path.c_str());
    if (!pidl)
        return;
    SHChangeNotifyEntry entry{pidl, FALSE};
    cookie = SHChangeNotifyRegister(window, SHCNRF_ShellLevel | SHCNRF_InterruptLevel | SHCNRF_NewDelivery,
                                    SHCNE_CREATE | SHCNE_DELETE | SHCNE_RENAMEITEM | SHCNE_RENAMEFOLDER |
                                        SHCNE_MKDIR | SHCNE_RMDIR | SHCNE_UPDATEDIR | SHCNE_UPDATEITEM,
                                    folder_change, 1, &entry);
    CoTaskMemFree(pidl);
    id = space.id;
}
void FolderWatch::receive(WPARAM wp, LPARAM lp) {
    PIDLIST_ABSOLUTE* items = nullptr;
    LONG event = 0;
    auto lock =
        SHChangeNotification_Lock(reinterpret_cast<HANDLE>(wp), static_cast<DWORD>(lp), &items, &event);
    if (lock)
        SHChangeNotification_Unlock(lock);
}

struct FolderDrop::Target final : IDropTarget {
    ULONG refs = 1;
    HWND window{};
    std::function<Space*()> destination;
    std::function<void()> changed, leave;
    std::function<bool(POINT)> hover;
    std::function<bool()> before;
    Microsoft::WRL::ComPtr<IDropTarget> shell;
    std::wstring space_id;
    bool dropping = false, outgoing = false;
    std::optional<POINT> returned;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        if (iid != IID_IUnknown && iid != IID_IDropTarget)
            return E_NOINTERFACE;
        *result = static_cast<IDropTarget*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto count = --refs;
        if (!count)
            delete this;
        return count;
    }
    bool inside(POINTL p) {
        if (!window)
            return false;
        POINT local{p.x, p.y};
        ScreenToClient(window, &local);
        return !hover || hover(local);
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD keys, POINTL p, DWORD* effect) override {
        if (!effect)
            return E_POINTER;
        if (outgoing)
            return DragOver(keys, p, effect);
        Space* s = window ? destination() : nullptr;
        if (s && data && ensure_folder(*s)) {
            space_id = s->id;
            shell = studio::shell::folder_target(window, space_folder(*s));
            if (shell) {
                const auto hr = shell->DragEnter(data, keys, p, effect);
                if (FAILED(hr) || !inside(p))
                    *effect = DROPEFFECT_NONE;
                return hr;
            }
        }
        *effect = DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD keys, POINTL p, DWORD* effect) override {
        if (!effect)
            return E_POINTER;
        if (outgoing) {
            *effect = inside(p) ? (*effect & DROPEFFECT_MOVE) : DROPEFFECT_NONE;
            return S_OK;
        }
        if (shell && inside(p))
            return shell->DragOver(keys, p, effect);
        *effect = DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        if (shell)
            shell->DragLeave();
        shell.Reset();
        if (window && leave)
            leave();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD keys, POINTL p, DWORD* effect) override {
        if (!effect)
            return E_POINTER;
        if (outgoing) {
            if (data && inside(p)) {
                POINT local{p.x, p.y};
                ScreenToClient(window, &local);
                returned = local;
            }
            // No file was transferred. Never signal that the source should delete it.
            *effect = DROPEFFECT_NONE;
            return S_OK;
        }
        dropping = true;
        const auto valid = [&] {
            const auto* s = window ? destination() : nullptr;
            return s && s->id == space_id;
        };
        if (!shell || !data || !inside(p) || !valid() || (before && !before()) || !valid()) {
            *effect = DROPEFFECT_NONE;
            dropping = false;
            return DragLeave();
        }
        auto receiver = std::move(shell);
        const auto hr = receiver->Drop(data, keys, p, effect);
        if (FAILED(hr))
            *effect = DROPEFFECT_NONE;
        if (valid()) {
            const bool updated = refresh_folder(*destination());
            if ((updated || *effect != DROPEFFECT_NONE) && changed)
                changed();
        }
        if (window && leave)
            leave();
        dropping = false;
        return hr;
    }
};
bool FolderDrop::attach(HWND window, std::function<Space*()> destination, std::function<void()> changed,
                        std::function<bool(POINT)> hover, std::function<void()> leave,
                        std::function<bool()> before_drop) {
    detach();
    target = new Target;
    target->window = window;
    target->destination = std::move(destination);
    target->changed = std::move(changed);
    target->hover = std::move(hover);
    target->leave = std::move(leave);
    target->before = std::move(before_drop);
    if (SUCCEEDED(RegisterDragDrop(window, target)))
        return true;
    target->Release();
    target = nullptr;
    return false;
}
std::optional<POINT> FolderDrop::run_drag(const std::function<void(IDropTarget&)>& start) {
    // DoDragDrop pumps a nested message loop; retain the exact source registration.
    Microsoft::WRL::ComPtr<Target> source(target);
    if (!source || source->outgoing)
        return {};
    source->returned.reset();
    source->outgoing = true;
    start(*source.Get());
    source->outgoing = false;
    return std::exchange(source->returned, std::nullopt);
}
bool FolderDrop::active() const { return target && (target->dropping || target->outgoing || target->shell); }
void FolderDrop::detach() {
    if (!target)
        return;
    const auto window = std::exchange(target->window, nullptr);
    RevokeDragDrop(window);
    target->Release();
    target = nullptr;
}
} // namespace studio
