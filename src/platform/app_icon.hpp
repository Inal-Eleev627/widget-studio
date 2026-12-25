#pragma once
#include <windows.h>
#include "resource.h"

namespace studio {
// LR_SHARED keeps resource handles valid for the registered window classes and tray.
inline HICON app_icon(HINSTANCE instance, int width, int height) {
    return static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_WIDGET_STUDIO), IMAGE_ICON,
                                         width, height, LR_SHARED));
}
inline bool set_app_icons(WNDCLASSEXW& type, HINSTANCE instance) {
    type.hIcon = app_icon(instance, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON));
    type.hIconSm = app_icon(instance, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
    return type.hIcon && type.hIconSm;
}
} // namespace studio
