#pragma once
#include "spaces.hpp"
#include <windows.h>
#include <shellscalingapi.h>
#include <algorithm>
#include <cmath>

namespace studio {
struct Diameters {
    RECT work{};
    UINT dpi=96;
    RECT bounds{};
    int limit() const {
        return std::max(1,static_cast<int>(std::min(work.right-work.left,work.bottom-work.top)));
    }
    int pixels(int dips) const {
        return static_cast<int>(std::clamp(dips*static_cast<double>(dpi)/96.+.5,1.,static_cast<double>(limit())));
    }
    int dips(float fraction) const {
        return std::max(1,static_cast<int>(std::lround(fraction*limit()*96./dpi)));
    }
    static Diameters for_space(const Space& s) {
        const POINT p=(s.x==-1 && s.y==-1)?POINT{0,0}:POINT{s.x,s.y};
        return for_monitor(MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST));
    }
    static Diameters for_monitor(HMONITOR monitor) {
        Diameters d;
        MONITORINFO info{sizeof(info)};
        if (GetMonitorInfoW(monitor, &info)) {
            d.work = info.rcWork;
            d.bounds = info.rcMonitor;
        } else {
            if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &d.work, 0) || IsRectEmpty(&d.work))
                d.work = {0, 0, 1, 1};
            d.bounds = d.work;
        }
        UINT x=96,y=96;
        if(SUCCEEDED(GetDpiForMonitor(monitor,MDT_EFFECTIVE_DPI,&x,&y)) && x) d.dpi=x;
        return d;
    }
};
}
