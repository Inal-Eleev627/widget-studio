#include "folder_index.hpp"
#include <windows.h>
#include <algorithm>

namespace studio {
namespace {
int compare_text(const std::wstring& a, const std::wstring& b) {
    return CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a.c_str(), -1,
                           b.c_str(), -1, nullptr, nullptr, 0) -
           CSTR_EQUAL;
}
struct Key {
    size_t index;
    bool directory = false;
    ULONGLONG value = 0;
    std::wstring extension;
};
} // namespace
void sort_items(Space& space, SortBy by, bool descending) { sort_indexed(space, by, descending, {}); }
bool sort_indexed(Space& space, SortBy by, bool descending, const FolderIndex& files) {
    space.sort_by = by;
    space.descending = descending && by != SortBy::Manual;
    if (by == SortBy::Manual)
        return false;
    auto& items = space.items;
    std::vector<Key> keys;
    keys.reserve(items.size());
    // Query once per item on folder changes, never inside the comparator or renderer.
    for (size_t i = 0; i < items.size(); ++i) {
        const auto& item = items[i];
        Key key{i, false, 0, {}};
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (const auto found = files.find(item.path); found != files.end()) {
            const auto& file = found->second;
            key.directory = (file.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (by == SortBy::Modified)
                key.value = file.modified;
            if (by == SortBy::Size)
                key.value = file.size;
        } else if (!item.path.empty() &&
                   GetFileAttributesExW(item.path.c_str(), GetFileExInfoStandard, &data)) {
            key.directory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (by == SortBy::Modified)
                key.value = (ULONGLONG(data.ftLastWriteTime.dwHighDateTime) << 32) |
                            data.ftLastWriteTime.dwLowDateTime;
            if (by == SortBy::Size)
                key.value = (ULONGLONG(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
        }
        if (by == SortBy::Type && !key.directory)
            key.extension =
                std::filesystem::path(item.path.empty() ? item.name : item.path).extension().wstring();
        keys.push_back(std::move(key));
    }
    std::stable_sort(keys.begin(), keys.end(), [&](const Key& a, const Key& b) {
        if (a.directory != b.directory)
            return a.directory;
        if (a.value != b.value)
            return descending ? a.value > b.value : a.value < b.value;
        int order = by == SortBy::Type ? compare_text(a.extension, b.extension) : 0;
        const auto& left = items[a.index];
        const auto& right = items[b.index];
        if (!order)
            order = compare_text(left.name, right.name);
        if (!order)
            order = compare_text(left.path, right.path);
        return descending ? order > 0 : order < 0;
    });
    bool reordered = false;
    for (size_t i = 0; i < keys.size(); ++i)
        if (keys[i].index != i || items[i].placement != Placement{}) {
            reordered = true;
            break;
        }
    if (!reordered)
        return false;
    std::vector<Item> sorted;
    sorted.reserve(items.size());
    for (const auto& key : keys) {
        auto& item = items[key.index];
        item.placement = {};
        sorted.push_back(std::move(item));
    }
    items = std::move(sorted);
    return true;
}
} // namespace studio
