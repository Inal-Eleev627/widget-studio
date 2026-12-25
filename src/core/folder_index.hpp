#pragma once
#include "spaces.hpp"
#include <cstdint>
#include <unordered_map>

namespace studio {
struct FileStats {
    unsigned long attributes;
    std::uint64_t size, modified;
    bool known = false;
};
using FolderIndex = std::unordered_map<std::wstring, FileStats>;
bool sort_indexed(Space& space, SortBy by, bool descending, const FolderIndex& files);
} // namespace studio
