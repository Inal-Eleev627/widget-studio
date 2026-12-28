#include "monitor_session.hpp"
#include "core/desktop_folder.hpp"
#include "core/diameters.hpp"
#include <shlobj.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>
#include <utility>

namespace studio::monitors {
namespace {
const wchar_t* tr(const wchar_t* ru, const wchar_t* en) {
    return ui::english ? en : ru;
}

ULONG watch(HWND window, const std::filesystem::path& path, bool recursive = false) {
    if (path.empty())
        return 0;
    auto* pidl = ILCreateFromPathW(path.c_str());
    if (!pidl)
        return 0;
    SHChangeNotifyEntry target{pidl, recursive};
    auto cookie =
        SHChangeNotifyRegister(window,
                               SHCNRF_NewDelivery | SHCNRF_InterruptLevel | SHCNRF_ShellLevel |
                                   (recursive ? SHCNRF_RecursiveInterrupt : 0),
                               (recursive ? SHCNE_UPDATEITEM : 0) | SHCNE_CREATE | SHCNE_DELETE |
                                   SHCNE_RENAMEITEM | SHCNE_RENAMEFOLDER | SHCNE_MKDIR | SHCNE_RMDIR,
                               shell_change, 1, &target);
    CoTaskMemFree(pidl);
    return cookie;
}
bool belongs(const Space& drop, const Profile& p) {
    return p.pending && (drop.monitor_profile == p.source.id || drop.monitor_profile == L"*");
}
bool approve(const Plan& plan, const Screen& target) {
    std::wstring preview =
        tr(L"Частичная совместимость. Новые позиции на экране ", L"Partial fit. New positions on display ");
    preview += std::to_wstring(target.number) + L" (" + std::to_wstring(plan.items.size()) + L")\n\n";
    for (size_t i = 0; i < std::min<size_t>(plan.items.size(), 10); ++i) {
        const auto& e = plan.items[i];
        preview += e.name.substr(0, 40) + L"   " + std::to_wstring(e.point.x - target.work.left) + L" × " +
                   std::to_wstring(e.point.y - target.work.top) + L"\n";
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
        if (personal)
            SHChangeNotifyDeregister(personal);
        if (shared)
            SHChangeNotifyDeregister(shared);
        personal = shared = 0;
    }
}
Session::~Session() {
    subscribe(false);
    for (auto& [dir, cookie] : watches)
        SHChangeNotifyDeregister(cookie);
    release_files();
}
void Session::notice(const wchar_t* message) const {
    if (interactive)
        MessageBoxW(nullptr, message, L"Widget Studio", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
}
void Session::warn() {
    if (warned || !interactive)
        return;
    warned = true;
    NOTIFYICONDATAW icon{sizeof(icon)};
    icon.hWnd = owner;
    icon.uID = 1;
    icon.uFlags = NIF_INFO;
    icon.dwInfoFlags = NIIF_WARNING;
    wcscpy_s(icon.szInfoTitle, L"Widget Studio");
    wcscpy_s(icon.szInfo, tr(L"Часть файлов не удалось перенести. Проверьте занятые имена и открытые файлы. "
                             L"Повторите восстановление в разделе «Мониторы».",
                             L"Some items could not be moved. Check for open files and name conflicts, then "
                             L"retry from Monitors."));
    Shell_NotifyIconW(NIM_MODIFY, &icon);
}
void Session::update_watches() {
    if (!interactive)
        return;
    std::set<std::filesystem::path> roots;
    for (const auto& p : state.profiles)
        for (const auto& e : p.entries)
            if (!e.slot.empty())
                roots.insert(std::filesystem::path(e.path).parent_path().parent_path());
    std::erase_if(watches, [&](const auto& it) {
        if (roots.contains(it.first))
            return false;
        SHChangeNotifyDeregister(it.second);
        return true;
    });
    for (const auto& root : roots)
        if (!watches.contains(root) && root.filename() == L"MonitorStorage")
            if (auto cookie = watch(owner, root, true))
                watches.emplace(root, cookie);
}
static bool has_files(const Profile& p) {
    return std::ranges::any_of(p.entries, [](const Entry& e) { return !e.slot.empty(); });
}
void Session::release_files() {
    if (!std::ranges::any_of(state.profiles, has_files))
        return;
    for (auto& p : state.profiles)
        if (!files.reconcile(p))
            warn();
    if (!checkpoint()) {
        warn();
        return;
    }
    for (auto& p : state.profiles)
        for (auto& e : p.entries)
            if (!files.put_back(e))
                warn();
    if (!checkpoint())
        warn();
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
    const UINT id =
        TrackPopupMenu(root, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, window, nullptr);
    DestroyMenu(root);
    if (id && id <= actions.size())
        enqueue(actions[id - 1]);
    else if (id)
        launch_peer(false);
}

bool Session::apply(Profile& p, const Screen& target, std::vector<Entry>& live, bool manual, bool arranged,
                    Action operation) {
    Profile candidate = p;
    if (target.id != p.active)
        for (auto& e : candidate.entries)
            e.placed = false;
    const auto layout = plan(candidate, target, live);
    if (layout.fit == Fit::Insufficient) {
        if (manual)
            notice(tr(L"Недостаточно места. Текущая раскладка сохранена.",
                      L"Insufficient room. The layout has been kept."));
        return false;
    }
    if (layout.fit == Fit::Partial && p.deployment != target.id &&
        (!manual || !interactive || !approve(layout, target)))
        return false;
    const auto connected = screens();
    auto device = std::ranges::find(connected, target.id, &Screen::id);
    if (device == connected.end() || !EqualRect(&device->work, &target.work) || device->dpi != target.dpi)
        return false;
    if (has_files(p)) {
        // Persist the target before returning any object. Shell enumeration is asynchronous.
        p.deployment = target.id;
        p.operation = operation;
        if (!checkpoint()) {
            warn();
            return false;
        }
        bool returned = false;
        for (auto& e : p.entries) {
            if (e.slot.empty())
                continue;
            if (files.put_back(e))
                returned = true;
            else
                warn();
        }
        if (returned) {
            schedule(false);
            return false;
        }
    }
    std::unordered_map<std::wstring_view, Entry*> by_id;
    for (auto& item : live)
        by_id.emplace(item.id, &item);
    std::vector<Entry> icons;
    std::vector<std::wstring> done;
    for (auto& e : layout.items) {
        const auto it = by_id.find(e.id);
        if (it == by_id.end() || !e.slot.empty())
            continue;
        auto* current = it->second;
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
    std::unordered_set<std::wstring_view> placed(done.begin(), done.end());
    for (const auto& e : layout.items)
        if (placed.contains(e.id))
            by_id.at(e.id)->point = e.point;
    if (manual && !has_files(p) && done.size() != layout.items.size())
        notice(arranged ? tr(L"Включено автоупорядочение значков Windows. Позиции не изменены.",
                             L"Windows auto-arrange is on. Icon positions were not changed.")
                        : tr(L"Проводник не подтвердил часть позиций. Повторите восстановление.",
                             L"Explorer could not confirm some positions. Retry restoration."));
    return done.size() == layout.items.size();
}

void Session::project(Spaces& spaces, std::vector<Entry>& live, const Screen& primary) {
    parked.clear();
    for (auto& p : state.profiles) {
        for (auto& e : p.entries) {
            const bool temporary = p.pending && !e.placed && settings.temporary;
            if (!e.widget)
                continue;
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
    can_park = false;
    const bool first = !started;
    if (first) {
        started = true;
        if (GetFileAttributesW(marker().c_str()) != INVALID_FILE_ATTRIBUTES && reveal())
            DeleteFileW(marker().c_str());
    }
    const auto action = std::exchange(command, {});
    const bool display = std::exchange(topology, false);
    const bool manual = std::exchange(moved, false) && !display;
    const bool was_enabled = settings.enabled;
    Settings next;
    if (!load_settings(next, settings_file())) {
        warn();
        return;
    }
    if (!was_enabled && (first || next.enabled) && !load_state(state, state_file())) {
        notice(tr(L"Снимок мониторов повреждён. Исходный файл сохранён.",
                  L"The monitor snapshot is invalid. The original file was preserved."));
        return;
    }
    if (!next.enabled || !next.temporary) {
        release_files();
        update_watches();
    }
    if (!next.enabled) {
        subscribe(false);
        settings = {};
        parked.clear();
        last_write.clear();
        return;
    }
    if (display || action || !was_enabled || settings.temporary != next.temporary) {
        warned = false;
        deferred.clear();
    }
    const bool auto_started = !settings.automatic && next.automatic;
    settings = std::move(next);
    subscribe(interactive);
    devices = screens();
    const auto primary = std::ranges::find(devices, true, &Screen::primary);
    std::vector<Entry> live;
    bool arranged = false;
    const bool had_icons = std::ranges::any_of(state.profiles, [](const auto& p) {
        return std::ranges::any_of(p.entries, [](const auto& e) { return !e.widget && e.slot.empty(); });
    });
    if (primary == devices.end() || !capture(live, arranged) ||
        (display && live.empty() && had_icons &&
         !std::ranges::any_of(state.profiles, [](const Profile& p) { return !p.deployment.empty(); }))) {
        if (!recovering) {
            schedule(true);
            recovering = true;
        } else if (action) {
            notice(tr(L"Снимок рабочего стола недоступен.", L"Desktop snapshot unavailable."));
        }
        // A transient Explorer restart must not remove access to already parked files.
        if (primary != devices.end())
            project(spaces, live, *primary);
        return;
    }
    recovering = false;
    for (auto& p : state.profiles) {
        if (!files.reconcile(p))
            warn();
        if (!p.deployment.empty() && std::ranges::find(devices, p.deployment, &Screen::id) == devices.end())
            p.deployment.clear();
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
    // A settings change can return files before Explorer has delivered its new rows.
    // Avoid losing their positions, without pretending that Shell confirmed a placement.
    if (!settings.temporary) {
        std::unordered_set<std::wstring_view> visible;
        for (const auto& item : live)
            visible.insert(item.id);
        for (const auto& p : state.profiles)
            if (p.pending)
                for (const auto& e : p.entries)
                    if (!e.widget && e.slot.empty() && !visible.contains(e.id) &&
                        e.id.starts_with(L"file:") && file_identity(e.path) == e.id) {
                        project(spaces, live, *primary);
                        return;
                    }
    }
    observe(state, devices, live, manual);
    // Persist the pre-restore identities before touching Explorer. Idempotent
    // read-back on restart handles interruption halfway through a transfer.
    if (!checkpoint()) {
        warn();
        project(spaces, live, *primary);
        return;
    }
    bool changed = false;
    for (auto& p : state.profiles) {
        const bool requested = action && (action->profile.empty() || action->profile == p.source.id);
        const bool resuming = !requested && !p.deployment.empty();
        if (!requested && !resuming &&
            (!p.pending || (!display && !auto_started && was_enabled) || !settings.automatic))
            continue;
        if (p.entries.empty())
            continue;
        const Screen* target = nullptr;
        if (resuming) {
            auto it = std::ranges::find(devices, p.deployment, &Screen::id);
            if (it != devices.end())
                target = &*it;
        } else if (requested && !action->target.empty()) {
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
        const auto operation = requested ? action->action : (resuming ? p.operation : Action::Restore);
        const bool completed = apply(p, *target, live, requested, arranged, operation);
        changed = true;
        if (completed) {
            p.deployment.clear();
            p.operation = Action::Restore;
        }
        if (completed && (operation == Action::Add || operation == Action::Prefer)) {
            auto b = std::ranges::find(settings.bindings, p.source.id, &Binding::id);
            if (b == settings.bindings.end()) {
                settings.bindings.push_back({p.source.id});
                b = settings.bindings.end() - 1;
            }
            if (target->id != p.source.id && std::ranges::find(b->devices, target->id) == b->devices.end())
                b->devices.push_back(target->id);
            if (operation == Action::Prefer)
                b->preferred = target->id;
            if (!save_settings(settings, settings_file())) {
                notice(tr(L"Не удалось сохранить привязку.", L"Could not save device binding."));
                continue;
            }
        }
    }
    if (changed && !checkpoint()) {
        warn();
        project(spaces, live, *primary);
        return;
    }
    project(spaces, live, *primary);
    can_park = settings.temporary;
    update_watches();
}

void Session::published(bool ready) {
    if (!std::exchange(can_park, false))
        return;
    if (!ready) {
        release_files();
        update_watches();
        return;
    }
    // Publish a working Drop first. Flush one intent for the batch, never one per icon.
    std::vector<Entry*> batch;
    for (auto& p : state.profiles) {
        if (!p.pending || !p.deployment.empty())
            continue;
        for (auto& e : p.entries) {
            if (e.placed || e.widget || !e.slot.empty() || !e.id.starts_with(L"file:") ||
                deferred.contains(e.id))
                continue;
            if (files.prepare(e))
                batch.push_back(&e);
            else {
                deferred.insert(e.id);
                warn();
            }
        }
    }
    if (batch.empty())
        return;
    if (!checkpoint()) {
        for (auto* e : batch)
            files.cancel(*e);
        warn();
        return;
    }
    bool changed = false;
    for (auto* e : batch) {
        if (files.park(*e))
            changed = true;
        else {
            deferred.insert(e->id);
            warn();
        }
    }
    if (!checkpoint())
        warn();
    if (changed) {
        update_watches();
        PostMessageW(owner, reload_message, 0, 0);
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
    std::unordered_map<std::wstring_view, const Item*> items;
    for (const auto& item : drop.items)
        items.emplace(item.path, &item);
    for (auto& p : state.profiles) {
        if (!belongs(drop, p))
            continue;
        const auto area = p.source.work;
        const float span = std::max(area.right - area.left, area.bottom - area.top) / 570.f;
        for (auto& e : p.entries) {
            const auto it = items.find(e.path.empty() ? e.id : e.path);
            if (it == items.end())
                continue;
            const auto* item = it->second;
            if (item->placement.x < 0)
                continue;
            e.point.x = std::lround((area.left + area.right) * .5f + (item->placement.x - 400) * span);
            e.point.y = std::lround((area.top + area.bottom) * .5f + (item->placement.y - 400) * span);
        }
    }
    if (!checkpoint())
        warn();
}
} // namespace studio::monitors
