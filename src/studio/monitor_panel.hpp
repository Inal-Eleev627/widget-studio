#pragma once
#include "core/monitor_profiles.hpp"
#include "core/monitor_shell.hpp"
#include "core/spaces.hpp"
#include <windows.h>
#include <algorithm>
#include <string>
#include <vector>

namespace studio {
// Native controls provide keyboard navigation and screen-reader names for the monitor workflow.
class MonitorPanel {
    enum Control { Enable = 701, Temporary, Automatic, Combined, Profiles, Name, Rename, Devices,
                   AddDevice, RemoveDevice, PreferDevice, Tint, RestoreAll, RestoreProfile, Once,
                   Refresh, Apply, Close, Details, Notice };
    HWND window_ = nullptr;
    HFONT font_ = nullptr;
    monitors::Settings settings_;
    monitors::State state_;
    std::vector<monitors::Screen> screens_, choices_;
    bool isolated_ = false, loading_ = false;
    int profile_ = -1;
    float scale_ = 1;
    static const wchar_t* tr(const wchar_t* ru, const wchar_t* en) { return ui::english ? en : ru; }
    HWND control(int id) const { return GetDlgItem(window_, id); }
    void label(int id, const std::wstring& value) { SetWindowTextW(control(id), value.c_str()); }
    HWND add(const wchar_t* type, const wchar_t* value, DWORD style, int id,
             int x, int y, int width, int height) {
        auto handle = CreateWindowExW(type == std::wstring(L"LISTBOX") || type == std::wstring(L"EDIT") ?
                                          WS_EX_CLIENTEDGE : 0,
                                      type, value, WS_CHILD | WS_VISIBLE | style,
                                      static_cast<int>(x * scale_), static_cast<int>(y * scale_),
                                      static_cast<int>(width * scale_), static_cast<int>(height * scale_),
                                      window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                      GetModuleHandleW(nullptr), nullptr);
        SendMessageW(handle, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        return handle;
    }
    monitors::Profile* current() {
        return profile_ >= 0 && static_cast<size_t>(profile_) < state_.profiles.size() ?
                   &state_.profiles[static_cast<size_t>(profile_)] : nullptr;
    }
    monitors::Binding& binding() {
        const auto id = current()->source.id;
        auto found = std::find_if(settings_.bindings.begin(), settings_.bindings.end(),
                                  [&](const auto& value) { return value.id == id; });
        if (found != settings_.bindings.end()) return *found;
        settings_.bindings.push_back({id, {}, {}, {}});
        return settings_.bindings.back();
    }
    const monitors::Screen* target() const {
        const auto index = SendMessageW(control(Devices), LB_GETCURSEL, 0, 0);
        return index >= 0 && static_cast<size_t>(index) < choices_.size() ? &choices_[index] : nullptr;
    }
    bool connected(const std::wstring& id) const {
        return std::any_of(screens_.begin(), screens_.end(), [&](const auto& s) { return s.id == id; });
    }
    static std::wstring description(const monitors::Screen& screen) {
        std::wstring value = screen.name.empty() ? screen.id : screen.name;
        if (screen.number > 0)
            value = std::wstring(tr(L"Монитор ", L"Monitor ")) + std::to_wstring(screen.number) + L" · " + value;
        const auto width = screen.bounds.right - screen.bounds.left;
        const auto height = screen.bounds.bottom - screen.bounds.top;
        if (width > 0 && height > 0)
            value += L" · " + std::to_wstring(width) + L" × " + std::to_wstring(height);
        return value;
    }
    void compatibility() {
        const auto* profile = current();
        const auto* screen = target();
        if (!profile || !screen)
            return;
        std::wstring text = std::to_wstring(profile->entries.size()) + tr(L" объектов. ", L" items. ");
        if (profile->pending)
            text += tr(L"Ожидает восстановления. ", L"Awaiting restore. ");
        if (!connected(screen->id)) {
            text += tr(L"Выбранный монитор отключён.", L"Selected display disconnected.");
        } else {
            std::vector<monitors::Entry> occupied;
            for (const auto& other : state_.profiles)
                for (auto e : other.entries) {
                    e.point = e.observed;
                    occupied.push_back(std::move(e));
                }
            const auto result = monitors::plan(*profile, *screen, occupied);
            text += tr(L"Совместимость по снимку — ", L"Estimated fit — ");
            switch (result.fit) {
            case monitors::Fit::Full: text += tr(L"полная", L"full"); break;
            case monitors::Fit::Partial: text += tr(L"частичная, потребуется подгонка", L"partial, layout adjustment required"); break;
            case monitors::Fit::Insufficient: text += tr(L"недостаточно места", L"insufficient space"); break;
            }
        }
        label(Details, text);
    }
    void buttons() {
        const auto* profile = current();
        const auto* screen = target();
        const bool available = profile && screen;
        const bool enabled = SendMessageW(control(Enable), BM_GETCHECK, 0, 0) == BST_CHECKED;
        for (const int id : {Temporary, Automatic, Combined, Tint}) EnableWindow(control(id), enabled);
        for (const int id : {Name, Rename, Devices}) EnableWindow(control(id), profile != nullptr);
        EnableWindow(control(RestoreAll), enabled && !state_.profiles.empty());
        bool bound = false;
        if (available) {
            auto& value = binding();
            bound = screen->id == profile->source.id ||
                    std::find(value.devices.begin(), value.devices.end(), screen->id) != value.devices.end();
        }
        EnableWindow(control(AddDevice), available && !bound && connected(screen->id));
        EnableWindow(control(RemoveDevice), available && bound && screen->id != profile->source.id);
        EnableWindow(control(PreferDevice), available);
        EnableWindow(control(RestoreProfile), enabled && available && connected(screen->id));
        EnableWindow(control(Once), enabled && available && connected(screen->id));
    }
    void devices() {
        loading_ = true;
        std::wstring selected;
        if (const auto* old = target()) selected = old->id;
        choices_.clear();
        SendMessageW(control(Devices), LB_RESETCONTENT, 0, 0);
        if (auto* profile = current()) {
            auto& value = binding();
            auto device = std::ranges::find(screens_, profile->source.id, &monitors::Screen::id);
            choices_.push_back(device == screens_.end() ? profile->source : *device);
            for (const auto& screen : screens_)
                if (screen.id != profile->source.id) choices_.push_back(screen);
            for (const auto& id : value.devices)
                if (std::none_of(choices_.begin(), choices_.end(), [&](const auto& s) { return s.id == id; })) {
                    monitors::Screen missing{};
                    missing.id = missing.name = id;
                    choices_.push_back(std::move(missing));
                }
            for (const auto& screen : choices_) {
                auto name = description(screen) + L" — " + tr(connected(screen.id) ? L"подключён" : L"отключён",
                                                                 connected(screen.id) ? L"connected" : L"disconnected");
                if (screen.id == profile->active) name += tr(L" · активный", L" · active");
                if (screen.id == value.preferred) name += tr(L" · приоритет", L" · preferred");
                if (screen.id == profile->source.id) name += tr(L" · исходный", L" · original");
                else if (std::find(value.devices.begin(), value.devices.end(), screen.id) != value.devices.end())
                    name += tr(L" · в профиле", L" · linked");
                SendMessageW(control(Devices), LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
            }
            int index = 0;
            for (size_t i = 0; i < choices_.size(); ++i)
                if (choices_[i].id == selected) index = static_cast<int>(i);
            SendMessageW(control(Devices), LB_SETCURSEL, index, 0);
            label(Name, monitors::profile_name(settings_, *profile));
            compatibility();
        } else {
            label(Name, L"");
            label(Details, tr(L"Профилей пока нет. Включите запоминание, нажмите «Применить», затем «Обновить».",
                              L"No profiles yet. Enable snapshots, choose Apply, then Refresh."));
        }
        loading_ = false;
        buttons();
    }
    void profiles() {
        loading_ = true;
        SendMessageW(control(Profiles), LB_RESETCONTENT, 0, 0);
        for (const auto& profile : state_.profiles) {
            const auto value = monitors::profile_name(settings_, profile) + L"  (" +
                               std::to_wstring(profile.entries.size()) + L")";
            SendMessageW(control(Profiles), LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(value.c_str()));
        }
        profile_ = state_.profiles.empty() ? -1 : std::clamp(profile_, 0, static_cast<int>(state_.profiles.size()) - 1);
        if (profile_ >= 0) SendMessageW(control(Profiles), LB_SETCURSEL, profile_, 0);
        loading_ = false;
        devices();
    }
    void controls() {
        font_ = CreateFontW(-static_cast<int>(15 * scale_), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        add(L"STATIC", tr(L"Раскладки ваших мониторов", L"Your monitor layouts"), 0, 0, 24, 18, 852, 26);
        add(L"BUTTON", tr(L"&Запоминать раскладку мониторов", L"&Remember monitor layouts"),
            BS_AUTOCHECKBOX | WS_TABSTOP, Enable, 24, 56, 850, 26);
        add(L"BUTTON", tr(L"Временные &пространства отключённых мониторов", L"&Temporary spaces for disconnected monitors"),
            BS_AUTOCHECKBOX | WS_TABSTOP, Temporary, 24, 88, 850, 25);
        add(L"BUTTON", tr(L"&Автоматически восстанавливать раскладку", L"&Automatically restore layouts"),
            BS_AUTOCHECKBOX | WS_TABSTOP, Automatic, 24, 119, 850, 25);
        add(L"BUTTON", tr(L"&Объединять отключённые мониторы в одно пространство", L"&Combine disconnected monitors in one space"),
            BS_AUTOCHECKBOX | WS_TABSTOP, Combined, 24, 150, 850, 25);
        add(L"STATIC", tr(L"Оттенок временных пространств", L"Temporary space tint"), 0, 0, 24, 190, 310, 24);
        add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, Tint, 345, 186, 220, 180);
        for (const auto* value : {tr(L"Голубой", L"Blue"), tr(L"Лиловый", L"Lilac"), tr(L"Персиковый", L"Peach"),
                                  tr(L"Мятный", L"Mint"), tr(L"Розовый", L"Pink")})
            SendMessageW(control(Tint), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(value));
        SendMessageW(control(Tint), CB_SETCURSEL, std::clamp(settings_.tint, 0, 4), 0);
        for (const auto pair : {std::pair{Enable, settings_.enabled}, {Temporary, settings_.temporary},
                               {Automatic, settings_.automatic}, {Combined, settings_.combined}})
            SendMessageW(control(pair.first), BM_SETCHECK, pair.second ? BST_CHECKED : BST_UNCHECKED, 0);
        add(L"STATIC", tr(L"&Профили · количество объектов", L"&Profiles · item count"), 0, 0, 24, 230, 265, 22);
        add(L"LISTBOX", L"", LBS_NOTIFY | WS_VSCROLL | WS_HSCROLL | WS_TABSTOP, Profiles, 24, 257, 265, 220);
        add(L"STATIC", tr(L"&Имя профиля", L"Profile &name"), 0, 0, 310, 230, 140, 22);
        add(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, Name, 310, 257, 368, 29);
        SendMessageW(control(Name), EM_SETLIMITTEXT, 255, 0);
        add(L"BUTTON", tr(L"Переименовать", L"Rename"), WS_TABSTOP, Rename, 690, 256, 186, 30);
        add(L"STATIC", tr(L"&Устройства · разрешение · состояние", L"&Devices · resolution · status"), 0, 0, 310, 296, 566, 22);
        add(L"LISTBOX", L"", LBS_NOTIFY | WS_VSCROLL | WS_HSCROLL | WS_TABSTOP, Devices, 310, 322, 566, 114);
        SendMessageW(control(Devices), LB_SETHORIZONTALEXTENT, static_cast<WPARAM>(1400 * scale_), 0);
        add(L"BUTTON", tr(L"Добавить в профиль", L"Add to profile"), WS_TABSTOP, AddDevice, 310, 446, 180, 31);
        add(L"BUTTON", tr(L"Отвязать", L"Unlink"), WS_TABSTOP, RemoveDevice, 501, 446, 145, 31);
        add(L"BUTTON", tr(L"Назначить приоритетным", L"Prefer for profile"), WS_TABSTOP, PreferDevice, 657, 446, 219, 31);
        add(L"STATIC", L"", 0, Details, 24, 487, 852, 40);
        add(L"STATIC", tr(L"Если Проводник не позволяет безопасно скрыть отдельные значки, оригиналы остаются видимыми. Исходный монитор сохраняется в профиле. Приоритет не меняет основной дисплей Windows.",
                           L"When Explorer cannot safely hide individual icons, originals remain visible. The original monitor stays linked. Profile priority does not change the Windows primary display."), 0, 0, 24, 529, 852, 50);
        add(L"BUTTON", tr(L"Восстановить на выбранном", L"Restore / transfer to selected"), WS_TABSTOP, RestoreProfile, 24, 586, 280, 34);
        add(L"BUTTON", tr(L"Использовать однократно", L"Use once"), WS_TABSTOP, Once, 316, 586, 240, 34);
        add(L"BUTTON", tr(L"Восстановить последнюю раскладку", L"Restore last layout"), WS_TABSTOP, RestoreAll, 568, 586, 308, 34);
        add(L"STATIC", L"", 0, Notice, 24, 630, 852, 28);
        add(L"BUTTON", tr(L"Об&новить", L"Re&fresh"), WS_TABSTOP, Refresh, 24, 670, 150, 34);
        add(L"BUTTON", tr(L"&Применить", L"&Apply"), WS_TABSTOP | BS_DEFPUSHBUTTON, Apply, 568, 670, 150, 34);
        add(L"BUTTON", tr(L"Закрыть", L"Close"), WS_TABSTOP, Close, 730, 670, 146, 34);
        profiles();
    }
    bool apply() {
        settings_.enabled = SendMessageW(control(Enable), BM_GETCHECK, 0, 0) == BST_CHECKED;
        settings_.temporary = SendMessageW(control(Temporary), BM_GETCHECK, 0, 0) == BST_CHECKED;
        settings_.automatic = SendMessageW(control(Automatic), BM_GETCHECK, 0, 0) == BST_CHECKED;
        settings_.combined = SendMessageW(control(Combined), BM_GETCHECK, 0, 0) == BST_CHECKED;
        settings_.tint = static_cast<int>(SendMessageW(control(Tint), CB_GETCURSEL, 0, 0));
        if (!isolated_ && !monitors::save_settings(settings_)) {
            label(Notice, tr(L"Не удалось сохранить настройки. Изменения не применены.", L"Could not save settings. Changes were not applied."));
            return false;
        }
        if (!isolated_ && !launch_peer(true)) {
            label(Notice, tr(L"Настройки сохранены. Не удалось запустить Runtime.", L"Settings saved. Could not start Runtime."));
            return false;
        }
        label(Notice, tr(L"Настройки применены. «Обновить» перечитает снимки Runtime.", L"Settings applied. Refresh to reload Runtime snapshots."));
        buttons();
        return true;
    }
    void command(int id, int notification) {
        if (loading_) return;
        if (id == Enable || id == Devices) {
            if (id == Devices && notification == LBN_SELCHANGE) compatibility();
            buttons();
            return;
        }
        if (id == Profiles && notification == LBN_SELCHANGE) {
            profile_ = static_cast<int>(SendMessageW(control(Profiles), LB_GETCURSEL, 0, 0)); devices(); return;
        }
        if (id == Close) { DestroyWindow(window_); return; }
        if (id == Apply) { apply(); return; }
        if (id == Refresh) {
            if (!isolated_) { monitors::load_state(state_); screens_ = monitors::screens(); }
            profiles(); return;
        }
        if (id == RestoreAll || id == RestoreProfile || id == Once) {
            const auto* profile = current();
            const auto* screen = target();
            if (id != RestoreAll && (!profile || !screen)) return;
            const auto profile_id = profile && id != RestoreAll ? profile->source.id : L"";
            const auto target_id = screen && id != RestoreAll ? screen->id : L"";
            if (!apply()) return;
            const bool sent = isolated_ || monitors::request(id == Once ? monitors::Action::Once : monitors::Action::Restore,
                                                             profile_id, target_id);
            label(Notice, sent ? tr(L"Запрос передан Runtime. Обновите список для проверки результата.", L"Request sent to Runtime. Refresh to check the result.") :
                                  tr(L"Runtime недоступен. Повторите команду после запуска.", L"Runtime unavailable. Retry after it starts."));
            return;
        }
        if (!current()) return;
        if (id == Rename) {
            wchar_t name[256]{};
            GetWindowTextW(control(Name), name, 256);
            std::wstring value(name);
            const auto first = value.find_first_not_of(L" \t\r\n");
            if (first == std::wstring::npos) { label(Notice, tr(L"Введите имя профиля.", L"Enter a profile name.")); return; }
            binding().name = value.substr(first, value.find_last_not_of(L" \t\r\n") - first + 1);
            profiles();
        } else if (const auto* screen = target()) {
            const auto target_id = screen->id;
            auto& value = binding();
            if (id == AddDevice || id == PreferDevice) {
                if (target_id != current()->source.id &&
                    std::find(value.devices.begin(), value.devices.end(), target_id) == value.devices.end())
                    value.devices.push_back(target_id);
                if (id == PreferDevice) value.preferred = target_id;
            } else if (id == RemoveDevice && target_id != current()->source.id) {
                std::erase(value.devices, target_id);
                if (value.preferred == target_id) value.preferred.clear();
            } else return;
            devices();
        }
        label(Notice, tr(L"Есть изменения. Нажмите «Применить» для сохранения.", L"Pending changes. Choose Apply to save."));
    }
    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wp, LPARAM lp) {
        auto* panel = reinterpret_cast<MonitorPanel*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            panel = static_cast<MonitorPanel*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            panel->window_ = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(panel));
        }
        if (panel) {
            if (message == WM_CREATE) { panel->controls(); return 0; }
            if (message == WM_COMMAND) { panel->command(LOWORD(wp), HIWORD(wp)); return 0; }
            if (message == WM_CLOSE) { DestroyWindow(window); return 0; }
        }
        return DefWindowProcW(window, message, wp, lp);
    }
    bool create(HWND owner) {
        WNDCLASSW type{};
        type.lpfnWndProc = procedure;
        type.hInstance = GetModuleHandleW(nullptr);
        type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        type.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        type.lpszClassName = L"WidgetStudio.Monitors";
        if (!RegisterClassW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
        MONITORINFO info{sizeof(info)};
        GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &info);
        scale_ = std::min(static_cast<float>(GetDpiForWindow(owner)) / 96.f, static_cast<float>(info.rcWork.bottom - info.rcWork.top - 64) / 730.f);
        scale_ = std::max(.5f, std::min(scale_, (info.rcWork.right - info.rcWork.left - 24) / 900.f));
        RECT area{0, 0, static_cast<LONG>(900 * scale_), static_cast<LONG>(726 * scale_)};
        AdjustWindowRectEx(&area, WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
        const int width = area.right - area.left, height = area.bottom - area.top;
        return CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT, type.lpszClassName,
                                tr(L"Мониторы — Widget Studio", L"Monitors — Widget Studio"),
                                WS_CAPTION | WS_SYSMENU, info.rcWork.left + (info.rcWork.right - info.rcWork.left - width) / 2,
                                info.rcWork.top + (info.rcWork.bottom - info.rcWork.top - height) / 2,
                                width, height, owner, nullptr, type.hInstance, this) != nullptr;
    }
public:
    ~MonitorPanel() { if (font_) DeleteObject(font_); }
    static void show(HWND owner) {
        MonitorPanel panel;
        const bool loaded = monitors::load_settings(panel.settings_);
        monitors::load_state(panel.state_);
        panel.screens_ = monitors::screens();
        if (!panel.create(owner)) return;
        if (!loaded) panel.label(Notice, tr(L"Настройки недоступны. Проверьте файл перед сохранением.", L"Settings unavailable. Check the file before saving."));
        EnableWindow(owner, FALSE);
        ShowWindow(panel.window_, SW_SHOW);
        SetFocus(panel.control(Enable));
        MSG message{};
        while (IsWindow(panel.window_)) {
            const auto result = GetMessageW(&message, nullptr, 0, 0);
            if (result <= 0) { if (!result) PostQuitMessage(static_cast<int>(message.wParam)); break; }
            if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE) { DestroyWindow(panel.window_); break; }
            if (!IsDialogMessageW(panel.window_, &message)) { TranslateMessage(&message); DispatchMessageW(&message); }
        }
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    static bool test(HWND owner) {
        MonitorPanel panel;
        panel.isolated_ = true;
        monitors::Screen source{};
        source.id = L"source"; source.name = L"Test display"; source.number = 2;
        source.bounds = {0, 0, 1920, 1080};
        monitors::Profile profile{}; profile.source = source;
        panel.state_.profiles.push_back(profile);
        auto target = source; target.id = L"target";
        panel.screens_.push_back(target);
        if (!panel.create(owner)) return false;
        bool ok = !IsWindowEnabled(panel.control(RestoreAll)) && !panel.settings_.enabled;
        SendMessageW(panel.control(Enable), BM_SETCHECK, BST_CHECKED, 0);
        panel.command(Enable, BN_CLICKED);
        SendMessageW(panel.control(Devices), LB_SETCURSEL, 1, 0);
        panel.command(AddDevice, BN_CLICKED);
        panel.command(AddDevice, BN_CLICKED);
        ok = ok && panel.binding().devices.size() == 1;
        panel.command(PreferDevice, BN_CLICKED);
        ok = ok && panel.binding().preferred == L"target";
        panel.command(RemoveDevice, BN_CLICKED);
        ok = ok && panel.binding().devices.empty() && panel.binding().preferred.empty();
        SetWindowTextW(panel.control(Name), L"  Work  ");
        panel.command(Rename, BN_CLICKED);
        ok = ok && panel.binding().name == L"Work" && panel.apply() && panel.settings_.enabled;
        DestroyWindow(panel.window_);
        return ok;
    }
};
} // namespace studio
