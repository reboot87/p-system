#pragma once
// App-layer adapters: the public AirUI API is platform-neutral, while a few
// page escape hatches still talk to Win32 directly. Keep every cast here so
// page code never spreads native handle conversions across the codebase.
#include <windows.h>
#include "AirUi.h"

namespace arecord {
namespace detail {

inline HWND Hwnd(air::ui::WindowHandle h)
{
    return reinterpret_cast<HWND>(h);
}

inline HDC Dc(air::ui::DeviceContextHandle h)
{
    return reinterpret_cast<HDC>(h);
}

// Hit testing and geometry stay on the neutral Rect, so pages follow the same
// closed-interval rule as every other self-drawn control. Empty rects never
// hit (a zero-area rect would otherwise contain the single point at its
// top-left corner).
inline bool Hit(const air::ui::Rect& r, const air::ui::Point& p)
{
    return !r.Empty() && r.Contains(p);
}

inline void Inflate(air::ui::Rect& r, int dx, int dy)
{
    r = r.Inflated(dx, dy);
}

inline void Offset(air::ui::Rect& r, int dx, int dy)
{
    r = r.Offset(dx, dy);
}

} // namespace detail
} // namespace arecord
