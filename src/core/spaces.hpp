#pragma once
#include "language.hpp"
#include "title_style.hpp"
#include "nebula_presets.hpp"
#include <string>
#include <vector>
#include <unordered_map>
#include <filesystem>

namespace studio {
std::wstring new_space_id();
struct Placement {
    int x = -1, y = -1; // Icon center in the open 800-unit drawing, or automatic.
    bool ordered = false;
    bool operator==(const Placement&) const = default;
};
struct Item {
    std::wstring name;
    std::wstring path; // empty only for preview samples
    int sample = -1;   // 0..8 = artwork for the starter set
    Placement placement{};
    bool operator==(const Item&) const = default;
};
enum class IconMode { Desktop, Small, Medium, Large, Adaptive };
enum class SortBy { Manual, Name, Size, Type, Modified };
enum class SpaceStyle { Drop, Nebula, Nova, Eclipse };
int desktop_icon_size();
struct SpaceSettings {
    IconMode icon_mode = IconMode::Desktop;
    std::wstring name = studio::ui::starter();
    int x = -1, y = -1; // center in screen pixels, pair (-1,-1) means auto-place
    int size = 144;     // Independent diameters in DIPs, bounded by the current work area on display.
    Shape closed_shape, open_shape;
    TitleStyle closed_title = TitleStyle::closed(), open_title;
    bool title_below = false, snap_to_grid = false;
    bool position_locked = false, open_on_click = false;
    int expanded_size = 392;
    int custom_rgb = -1;   // 0xRRGGBB; -1 retains the original water preset.
    int tint = 0;          // 0 blue, 1 lilac, 2 peach, 3 mint, 4 pink
    int transparency = 65; // 0..100
    int blur = 18;         // 0..36
    int duration = 450;    // 300..1600 ms
    SpaceStyle style = SpaceStyle::Drop;
    bool cosmic() const { return style != SpaceStyle::Drop; }
    bool supports_shape() const { return style == SpaceStyle::Drop || style == SpaceStyle::Nebula; }
    NebulaPreset closed_nebula = NebulaPreset::Classic, open_nebula = NebulaPreset::Classic;
    const Shape& effective_shape(const Shape& saved, NebulaPreset preset) const {
        static const Shape builtin;
        if (style == SpaceStyle::Nebula && preset != NebulaPreset::Classic)
            return nebula_outline(preset);
        return supports_shape() ? saved : builtin;
    }
    const Shape& effective_closed_shape() const {
        return effective_shape(closed_shape, closed_nebula);
    }
    const Shape& effective_open_shape() const {
        return effective_shape(open_shape, open_nebula);
    }
    bool ripple = true;
    bool visible = true;
    std::wstring id = new_space_id();
    std::filesystem::path desktop_folder;
    bool originally_hidden = false;
    std::filesystem::path restore_path;
    std::filesystem::path storage_volume; // Empty selects the profile-local store.
    bool converted() const { return !restore_path.empty() || !desktop_folder.empty(); }
    SortBy sort_by = SortBy::Manual;
    bool descending = false;
    bool operator==(const SpaceSettings&) const = default;
};
struct Space : SpaceSettings {
    std::vector<Item> items;
    std::wstring monitor_profile; // Runtime-only projection, never part of spaces.ini.
    bool operator==(const Space&) const = default;
};
void merge_layout(Space& current, const Space& edited);
void sort_items(Space& space, SortBy by, bool descending);
using Spaces = std::vector<Space>;
const std::wstring& sample_name(int index);
Spaces defaults();
std::filesystem::path config_path();
std::filesystem::path space_folder(const SpaceSettings& space,
                                   const std::filesystem::path& config = config_path());
bool ensure_folder(const Space& space, const std::filesystem::path& config = config_path());
bool managed_item(const Space& space, const Item& item, const std::filesystem::path& config = config_path());
bool refresh_folder(Space& space, const std::filesystem::path& config = config_path());
std::wstring display_name(const std::filesystem::path& path);
// Views refer to the current model only for the duration of a reload.
struct LoadOptions {
    bool visible_only = false;
    std::unordered_map<std::wstring_view, std::wstring_view> names;
    void remember(const Space& space);
};
Spaces load_spaces(const std::filesystem::path& path = config_path(), bool* loaded = nullptr,
                   const LoadOptions& options = {});
bool save_spaces(const Spaces& spaces, const std::filesystem::path& path = config_path());
bool add_file(Space& space, const std::wstring& path);
bool open_item(const Item& item);
bool launch_peer(bool runtime); // true: start WidgetRuntime.exe, false: WidgetStudio.exe
inline constexpr wchar_t runtime_class[] = L"WidgetStudio.Runtime.Control";
inline constexpr wchar_t studio_class[] = L"WidgetStudio.Editor";
inline constexpr unsigned reload_message = 0x8000 + 74; // posted to top-level control window after save
inline constexpr unsigned raise_message = 0x8000 + 75;
} // namespace studio
