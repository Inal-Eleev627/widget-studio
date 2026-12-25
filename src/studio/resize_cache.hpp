#pragma once
#include <windows.h>
namespace studio {
// Keep a device-compatible frame throughout the modal sizing loop.
class ResizeCache {
    HDC memory=CreateCompatibleDC(nullptr);
    HBITMAP buffer=nullptr;
    HGDIOBJ original=nullptr;
    int width=0, height=0;
public:
    ResizeCache()=default;
    ResizeCache(const ResizeCache&)=delete;
    ResizeCache& operator=(const ResizeCache&)=delete;
    ~ResizeCache(){
        if(original) SelectObject(memory,original);
        if(buffer) DeleteObject(buffer);
        if(memory) DeleteDC(memory);
    }
    HDC prepare(HDC screen,int w,int h) {
        if(width==w && height==h && buffer) return memory;
        auto next=CreateCompatibleBitmap(screen,w,h);
        if(!memory || !next) {if(next) DeleteObject(next);return nullptr;}
        auto previous=SelectObject(memory,next);
        if(!previous) {DeleteObject(next);return nullptr;}
        if(!original) original=previous;
        if(buffer) DeleteObject(buffer);
        buffer=next;
        width=w;height=h;
        return memory;
    }
    bool copy(HDC dc,int w,int h) const {
        if(!buffer) return false;
        if(w==width && h==height) return BitBlt(dc,0,0,w,h,memory,0,0,SRCCOPY)!=FALSE;
        const int mode=SetStretchBltMode(dc,COLORONCOLOR);
        const bool ok=StretchBlt(dc,0,0,w,h,memory,0,0,width,height,SRCCOPY)!=FALSE;
        SetStretchBltMode(dc,mode);
        return ok;
    }
};
}
