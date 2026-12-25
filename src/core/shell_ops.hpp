#pragma once
#include <windows.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <filesystem>
#include <string>
#include <vector>

namespace studio::shell {
using Paths = std::vector<std::wstring>;

// Call on an OLE-initialized STA. Native Shell dialogs use owner when provided.
// The caller creates backing folders and owns RegisterDragDrop/RevokeDragDrop.
Microsoft::WRL::ComPtr<IDropTarget> folder_target(HWND owner, const std::filesystem::path& folder);
Microsoft::WRL::ComPtr<IDataObject> data_object(const Paths& paths);
DWORD drag(HWND owner, const Paths& paths);
bool clipboard(const Paths& paths, bool cut);
bool paste(HWND owner, const std::filesystem::path& folder, bool as_link = false);
bool rename(HWND owner, const std::wstring& path, const std::wstring& new_name);
bool remove(HWND owner, const Paths& paths, bool permanent = false);
bool context(HWND owner, const Paths& paths, POINT screen);
bool properties(HWND owner, const Paths& paths);
std::wstring info_tip(const std::wstring& path);
// Forward these messages from the owner's window procedure while a menu is open.
bool menu_message(UINT message, WPARAM wparam, LPARAM lparam, LRESULT& result);
bool create_shortcuts(HWND owner, const Paths& paths, const std::filesystem::path& folder);
} // namespace studio::shell
