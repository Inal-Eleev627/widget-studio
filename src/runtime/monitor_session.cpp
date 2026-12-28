#include "monitor_session.hpp"
#include "core/desktop_folder.hpp"
#include "core/diameters.hpp"
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <utility>

namespace studio::monitors {
namespace {
const wchar_t* tr(const wchar_t* ru, const wchar_t* en) { return ui::english ? en : ru; }

ULONG watch(HWND window, const std::filesystem::path& path) {
    if (path.empty())
        return 0;
    auto* pidl = ILCreateFromPathW(path.c_str());
    if (!pidl)
        return 0;
    SHChangeNotifyEntry target{pidl, FALSE};
    auto cookie = SHChangeNotifyRegister(window, SHCNRF_NewDelivery | SHCNRF_InterruptLevel | SHCNRF_ShellLevel,
        SHCNE_CREATE | SHCNE_DELETE | SHCNE_RENAMEITEM | SHCNE_RENAMEFOLDER | SHCNE_MKDIR | SHCNE_RMDIR,
        shell_change, 1, &target);
    CoTaskMemFree(pidl);
    return cookie;
}
bool belongs(const Space& drop, const Profile& p) {
    return p.pending && (drop.monitor_profile == p.source.id || drop.monitor_profile == L"*");
}
void notice(const wchar_t* message) {
    MessageBoxW(nullptr, message, L"Widget Studio", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
}
bool approve(const Plan& plan, const Screen& target) {
    std::wstring preview = tr(L"Частичная совместимость. Новые позиции на экране ", L"Partial fit. New positions on display ");
    preview += std::to_wstring(target.number) + L" (" + std::to_wstring(plan.items.size()) + L")\n\n";
    for (size_t i = 0; i < std::min<size_t>(plan.items.size(), 10); ++i) {
        const auto& e = plan.items[i];
        preview += e.name.substr(0, 40) + L"   " + std::to_wstring(e.point.x - target.work.left) +
                   L" × " + std::to_wstring(e.point.y - target.work.top) + L"\n";
    }
    if (plan.items.size() > 10)
        preview += L"…\n";
    preview += tr(L"\nПрименить эту раскладку?", L"\nApply this layout?");
    return MessageBoxW(nullptr, preview.c_str(), L"Widget Studio",
                       MB_OKCANCEL | MB_DEFBUTTON2 | MB_ICONQUESTION | MB_SETFOREGROUND) == IDOK;
}
} // namespace

std::optional<Command> decode(const COPYDATASTRUCT& data) {
    if (data.dwData != command_tag || !data.lpData || data.cbData < 3 * sizeof(wchar_t) ||
        data.cbData > 32768 || data.cbData % sizeof(wchar_t))
        return {};
    std::wstring_view raw(static_cast<const wchar_t*>(data.lpData), data.cbData / sizeof(wchar_t));
    if (raw.front() > static_cast<wchar_t>(Action::Prefer) || raw.back())
        return {};
    auto action = static_cast<Action>(raw.front());
    raw.remove_prefix(1);
    raw.remove_suffix(1);
    const auto split = raw.find(L'\0');
    if (split == raw.npos || raw.find(L'\0', split + 1) != raw.npos)
        return {};
    return Command{action, std::wstring(raw.substr(0, split)), std::wstring(raw.substr(split + 1))};
}

void Session::subscribe(bool enable) {
    if (enable && !personal && !shared) {
        const auto paths = desktop_paths();
        personal = watch(owner, paths.personal);
        shared = watch(owner, paths.shared);
    } else if (!enable) {
        if (personal) SHChangeNotifyDeregister(personal);
        if (shared) SHChangeNotifyDeregister(shared);
        personal = shared = 0;
    }
}
Session::~Session() {
    subscribe(false);
    release_icons();
}
void Session::release_icons() {
    if (hidden && reveal()) {
        DeleteFileW(marker().c_str());
        hidden = false;
    }
}
void Session::schedule(bool display, bool gesture) {
    if (!settings.enabled || !owner)
        return;
    topology |= display;
    moved |= gesture;
    SetTimer(owner, reconcile_timer, topology ? 550 : 300, nullptr);
}
bool Session::enqueue(Command value) {
    if (command || !owner)
        return false;
    command = std::move(value);
    return PostMessageW(owner, reload_message, 0, 0) != FALSE;
}

void Session::menu(HWND window, const Space& drop, POINT point) {
    HMENU root = CreatePopupMenu();
    std::vector<Command> actions;
    const auto connected = screens();
    for (const auto& p : state.profiles) {
        if (!belongs(drop, p))
            continue;
        HMENU targets = CreatePopupMenu();
        for (const auto& d : connected) {
            HMENU choices = CreatePopupMenu();
            auto add = [&](Action action, const wchar_t* title) {
                actions.push_back({action, p.source.id, d.id});
                AppendMenuW(choices, MF_STRING, actions.size(), title);
            };
            add(Action::Once, tr(L"Использовать однократно", L"Use once"));
            add(Action::Add, tr(L"Добавить в профиль", L"Add to profile"));
            add(Action::Prefer, tr(L"Назначить основным для профиля", L"Prefer for profile"));
            const auto label = std::to_wstring(d.number) + L" · " + d.name;
            AppendMenuW(targets, MF_POPUP, reinterpret_cast<UINT_PTR>(choices), label.c_str());
        }
        auto label = profile_name(settings, p) + tr(L" · Развернуть на мониторе", L" · Deploy to monitor");
        AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(targets), label.c_str());
    }
    AppendMenuW(root, MF_STRING, actions.size() + 1, ui::open_studio());
    const UINT id = TrackPopupMenu(root, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, window, nullptr);
    DestroyMenu(root);
    if (id && id <= actions.size())
        enqueue(actions[id - 1]);
    else if (id)
        launch_peer(false);
}

bool Session::apply(Profile& p, const Screen& target, std::vector<Entry>& live, bool manual, bool arranged) {
    Profile candidate = p;
    if (target.id != p.active)
        for (auto& e : candidate.entries)
            e.placed = false;
    const auto layout = plan(candidate, target, live);
    if (layout.fit == Fit::Insufficient) {
        if (manual)
            notice(tr(L"Недостаточно места. Текущая раскладка сохранена.", L"Insufficient room. The layout has been kept."));
        return false;
    }
    if (layout.fit == Fit::Partial && (!manual || !approve(layout, target)))
        return false;
    const auto connected = screens();
    auto device = std::ranges::find(connected, target.id, &Screen::id);
    if (device == connected.end() || !EqualRect(&device->work, &target.work) || device->dpi != target.dpi)
        return false;
    std::vector<Entry> icons;
    std::vector<std::wstring> done;
    for (auto& e : layout.items) {
        auto current = std::ranges::find(live, e.id, &Entry::id);
        if (current == live.end())
            continue;
        if (e.widget || (current->point.x == e.point.x && current->point.y == e.point.y))
            done.push_back(e.id);
        else
            icons.push_back(e);
    }
    if (!arranged && !icons.empty()) {
        auto verified = restore(icons);
        done.insert(done.end(), verified.begin(), verified.end());
    }
    confirm(p, target, layout, done);
    for (const auto& e : layout.items) {
        auto current = std::ranges::find(live, e.id, &Entry::id);
        if (current != live.end() && std::ranges::find(done, e.id) != done.end())
            current->point = e.point;
    }
    if (manual && done.size() != layout.items.size())
        notice(arranged ? tr(L"Включено автоупорядочение значков Windows. Позиции не изменены.",
                             L"Windows auto-arrange is on. Icon positions were not changed.") :
                          tr(L"Проводник не подтвердил часть позиций. Повторите восстановление.",
                             L"Explorer could not confirm some positions. Retry restoration."));
    return done.size() == layout.items.size();
}

void Session::project(Spaces& spaces, std::vector<Entry>& live, const Screen& primary) {
    parked.clear();
    hide.clear();
    for (auto& p : state.profiles) {
        for (auto& e : p.entries) {
            const bool temporary = p.pending && !e.placed && settings.temporary;
            if (!e.widget) {
                if (temporary && !e.path.empty() && !e.id.starts_with(L"shell:"))
                    hide.push_back(e);
                continue;
            }
            auto it = std::ranges::find(spaces, e.id, &Space::id);
            if (it == spaces.end())
                continue;
            if (temporary) {
                parked.push_back(std::move(*it));
                spaces.erase(it);
            } else if (!p.active.empty() && (!p.pending || e.placed)) {
                it->x = e.observed.x;
                it->y = e.observed.y;
            }
        }
    }
    auto extra = temporary_spaces(settings, state, primary, live);
    spaces.insert(spaces.end(), std::make_move_iterator(extra.begin()), std::make_move_iterator(extra.end()));
}

void Session::refresh(HWND control, Spaces& spaces) {
    owner = control;
    if (!started) {
        started = true;
        hidden = GetFileAttributesW(marker().c_str()) != INVALID_FILE_ATTRIBUTES;
        release_icons();
    }
    const auto action = std::exchange(command, {});
    const bool display = std::exchange(topology, false);
    const bool manual = std::exchange(moved, false) && !display;
    const bool was_enabled = settings.enabled;
    Settings next;
    if (!load_settings(next, settings_file()) || !next.enabled) {
        subscribe(false);
        release_icons();
        settings = {};
        state = {};
        parked.clear();
        hide.clear();
        return;
    }
    const bool auto_started = !settings.automatic && next.automatic;
    if (!was_enabled && !load_state(state, state_file())) {
        notice(tr(L"Снимок мониторов повреждён. Исходный файл сохранён.",
                  L"The monitor snapshot is invalid. The original file was preserved."));
        return;
    }
    settings = std::move(next);
    subscribe(folder == config_path().parent_path());
    if (display || action || !settings.temporary)
        release_icons();
    devices = screens();
    const auto primary = std::ranges::find(devices, true, &Screen::primary);
    std::vector<Entry> live;
    bool arranged = false;
    const bool had_icons = std::ranges::any_of(state.profiles, [](const auto& p) {
        return std::ranges::any_of(p.entries, [](const auto& e) { return !e.widget; });
    });
    if (primary == devices.end() || !capture(live, arranged) ||
        (display && live.empty() && had_icons && !hidden)) {
        if (!recovering) {
            schedule(true);
            recovering = true;
        } else if (action) {
            notice(tr(L"Снимок рабочего стола недоступен.", L"Desktop snapshot unavailable."));
        }
        release_icons();
        hide.clear();
        return;
    }
    recovering = false;
    if (hidden) {
        // View-only omission must never be confused with a deletion.
        for (const auto& item : hide)
            if (std::ranges::find(live, item.id, &Entry::id) == live.end() &&
                GetFileAttributesW(item.path.c_str()) != INVALID_FILE_ATTRIBUTES) {
                auto projected = item;
                projected.point = item.observed;
                live.push_back(std::move(projected));
            }
    }
    for (const auto& space : spaces) {
        if (!space.visible || (space.x == -1 && space.y == -1))
            continue;
        const auto diameters = Diameters::for_space(space);
        const auto size = diameters.pixels(space.size);
        POINT center{space.x, space.y};
        for (auto& p : state.profiles) {
            const auto screen = std::ranges::find(devices, p.active, &Screen::id);
            if (screen == devices.end())
                continue;
            auto e = std::ranges::find(p.entries, space.id, &Entry::id);
            if (e != p.entries.end() && (!p.pending || e->placed)) {
                // A profile may have been deployed on a replacement display or
                // returned to its source at a different virtual desktop origin.
                center.x = e->observed.x + screen->work.left - p.active_work.left;
                center.y = e->observed.y + screen->work.top - p.active_work.top;
                break;
            }
        }
        live.push_back({space.id, space.name, space_folder(space).wstring(), center, {size, size}, true});
    }
    const auto before = state;
    observe(state, devices, live, manual);
    // Persist the pre-restore identities before touching Explorer. Idempotent
    // read-back on restart handles interruption halfway through a transfer.
    if (!save_state(state, state_file())) {
        state = before;
        release_icons();
        hide.clear();
        return;
    }
    bool changed = false;
    for (auto& p : state.profiles) {
        const bool requested = action && (action->profile.empty() || action->profile == p.source.id);
        if (!requested && (!p.pending || (!display && !auto_started && was_enabled) || !settings.automatic))
            continue;
        if (p.entries.empty())
            continue;
        const Screen* target = nullptr;
        if (requested && !action->target.empty()) {
            auto it = std::ranges::find(devices, action->target, &Screen::id);
            if (it != devices.end())
                target = &*it;
        } else {
            auto policy = settings;
            if (requested)
                policy.automatic = true;
            target = select(policy, p, devices);
        }
        if (!target)
            continue;
        const bool completed = apply(p, *target, live, requested, arranged);
        changed = true;
        if (completed && requested && (action->action == Action::Add || action->action == Action::Prefer)) {
            auto b = std::ranges::find(settings.bindings, p.source.id, &Binding::id);
            if (b == settings.bindings.end()) {
                settings.bindings.push_back({p.source.id});
                b = settings.bindings.end() - 1;
            }
            if (target->id != p.source.id && std::ranges::find(b->devices, target->id) == b->devices.end())
                b->devices.push_back(target->id);
            if (action->action == Action::Prefer)
                b->preferred = target->id;
            if (!save_settings(settings, settings_file())) {
                notice(tr(L"Не удалось сохранить привязку.", L"Could not save device binding."));
                continue;
            }
        }
    }
    if (changed && !save_state(state, state_file())) {
        release_icons();
        hide.clear();
        return;
    }
    project(spaces, live, *primary);
}

void Session::published(bool ready) {
    if (!ready || hide.empty()) {
        release_icons();
        return;
    }
    if (unsupported || hidden)
        return;
    // Journal first, and omit only once all temporary HWNDs exist.
    HANDLE token = CreateFileW(marker().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
    if (token == INVALID_HANDLE_VALUE)
        return;
    CloseHandle(token);
    hidden = conceal(hide);
    if (!hidden) {
        unsupported = true;
        DeleteFileW(marker().c_str());
    }
}

void Session::forget(const std::wstring& widget) {
    if (!settings.enabled)
        return;
    for (auto& p : state.profiles)
        std::erase_if(p.entries, [&](const Entry& e) { return e.widget && e.id == widget; });
    schedule(false, true);
}

void Session::reposition(const Space& drop) {
    for (auto& p : state.profiles) {
        if (!belongs(drop, p))
            continue;
        const auto area = p.source.work;
        const float span = std::max(area.right - area.left, area.bottom - area.top) / 570.f;
        for (auto& e : p.entries) {
            const auto item = std::ranges::find(drop.items, e.path.empty() ? e.id : e.path, &Item::path);
            if (item == drop.items.end() || item->placement.x < 0)
                continue;
            e.point.x = std::lround((area.left + area.right) * .5f + (item->placement.x - 400) * span);
            e.point.y = std::lround((area.top + area.bottom) * .5f + (item->placement.y - 400) * span);
        }
    }
    save_state(state, state_file());
}
} // namespace studio::monitors
