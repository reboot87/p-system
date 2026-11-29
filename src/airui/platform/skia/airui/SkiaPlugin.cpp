// ============================================================
// AirUI - SkiaPlugin.cpp
// The dynamically loadable Skia backend (airui-skia.dll).
//
// The application never links a Skia SDK: it loads this library at
// runtime, checks the ABI, and calls the C functions below. The
// returned opaque handle is an IPainter* owned by this module; the
// plugin's destroy() runs the virtual destructor (which flushes the
// frame to the native surface), so no object ownership crosses a
// module/CRT boundary.
// ============================================================
#include "airui/SkiaPluginAbi.h"
#include "airui/SkiaSurface.h"

#if defined(_WIN32)
// The native device-context type used by the warm-pool surface path below
// lives here, not in the plugin ABI header. Included after the AirUI headers
// so the Win32 function-like macros cannot rewrite their declarations.
#include <windows.h>
#endif

#if defined(_WIN32)
#define AIRUI_PLUGIN_EXPORT extern "C" __declspec(dllexport)
#else
#define AIRUI_PLUGIN_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {

// Static, process-lifetime description negotiated by the host before any
// painter is created. size / abi / painterIfaceRev must all match what
// the host expects (see PaintProviders.cpp LoadPlugin()); the host logs
// and falls back to GDI on any mismatch.
const AiruiPluginDesc g_desc = {
    sizeof(AiruiPluginDesc),
    AIRUI_PLUGIN_ABI,
    AIRUI_CAP_WIDE_TEXT | AIRUI_CAP_SYMBOL_FALLBACK,
    AIRUI_PAINTER_IFACE_REV,
};

// The handle is the IPainter subobject pointer produced by create().
// SkiaFrame derives from IPainter by non-virtual single inheritance,
// so this downcast is well defined for handles we created ourselves.
air::ui::SkiaFrame* FrameFrom(void* handle)
{
    return static_cast<air::ui::SkiaFrame*>(
        reinterpret_cast<air::ui::IPainter*>(handle));
}

} // namespace

AIRUI_PLUGIN_EXPORT const AiruiPluginDesc* AIRUI_SKIA_CALL
airui_skia_describe()
{
    return &g_desc;
}

AIRUI_PLUGIN_EXPORT void* AIRUI_SKIA_CALL airui_skia_create(
    void* surface, int l, int t, int r, int b)
{
    using air::ui::IPainter;
    using air::ui::Rect;
    using air::ui::SkiaFrame;

    SkiaFrame* frame = nullptr;
#ifdef _WIN32
    if (surface)
        // A windowed frame comes from the warm pool: the DIB, surface
        // and painter of the previous paint are reused, since opening a
        // new one cost a quarter of the frame.
        frame = air::ui::AcquireSkiaFrame(static_cast<HDC>(surface),
                                          Rect(l, t, r, b));
    else
#endif
        frame = new SkiaFrame(r - l, b - t);

    if (!frame || !frame->Valid()) {
#ifdef _WIN32
        air::ui::ReleaseSkiaFrame(frame);   // null-safe, drops a broken frame
#else
        delete frame;
#endif
        return nullptr;
    }
    return static_cast<IPainter*>(frame);
}

AIRUI_PLUGIN_EXPORT void AIRUI_SKIA_CALL airui_skia_destroy(void* handle)
{
    if (!handle) return;
    air::ui::SkiaFrame* frame = FrameFrom(handle);
    // Destruction is the end of the frame: composite it to the target,
    // then keep it warm for the next paint instead of freeing 8 MB.
    frame->Present();
#ifdef _WIN32
    air::ui::ReleaseSkiaFrame(frame);
#else
    delete frame;
#endif
}

AIRUI_PLUGIN_EXPORT const void* AIRUI_SKIA_CALL airui_skia_pixels(void* handle)
{
    return handle ? FrameFrom(handle)->Pixels() : nullptr;
}

AIRUI_PLUGIN_EXPORT uint64_t AIRUI_SKIA_CALL airui_skia_row_bytes(void* handle)
{
    return handle ? static_cast<uint64_t>(FrameFrom(handle)->RowBytes()) : 0u;
}
