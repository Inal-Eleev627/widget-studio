#pragma once
#include "desktop_folder.hpp"
#include "monitor_profiles.hpp"

namespace studio::monitors {
std::wstring file_identity(const std::filesystem::path& path);

class MonitorFiles {
    std::filesystem::path snapshot;
    Desktops desktops;
    mutable std::filesystem::path personal, shared;
    std::filesystem::path storage(const Entry&) const;
    std::filesystem::path slot_path(const Entry& e) const;

public:
    MonitorFiles(std::filesystem::path file, Desktops roots)
        : snapshot(std::move(file)), desktops(std::move(roots)) {}
    bool prepare(Entry&) const;
    bool park(Entry&) const;
    void cancel(Entry&) const;
    bool reconcile(Profile&) const;
    bool put_back(Entry&) const;
};
} // namespace studio::monitors
