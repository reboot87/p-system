#pragma once
// ============================================================
// AirUI - WindowLoop.h
// Platform-free window host: pump one IWindow, paint one frame.
//
// This is the skeleton a window shell on another host toolkit needs:
// the backend owns the native window and its paint cycle, the core
// owns "when to paint" and what to draw.
//
//   IWindow            <- backend: messages, size, repaint requests
//   IFrameSource       <- backend: open/present one frame, hand over IPainter
//   WindowLoop (this)  <- core: pump, coalesce redraws, run the paint callback
//
// The current desktop shell keeps its own loop (it has partial-repaint
// and freeze/unfreeze rules the generic loop does not model), so this
// is a prototype: it exists to prove a second shell can be driven from
// core without duplicating the event plumbing, and it is covered by
// test_window_loop on every platform.
// ============================================================
#include "airui/hal.h"

#include <functional>
#include <utility>

namespace air {
namespace ui {

// Supplies the painter for one frame. The loop calls BeginFrame,
// invokes the paint callback, then EndFrame (which presents).
class IFrameSource
{
public:
    virtual ~IFrameSource() = default;

    // Opens a frame for the client area. Returns the painter to draw
    // with, or nullptr when the backend cannot start a frame; the loop
    // then skips this paint instead of drawing into a stale surface.
    virtual IPainter* BeginFrame(const Rect& client) = 0;

    // Presents the frame opened by the matching BeginFrame. Called once
    // per successful BeginFrame, even when no paint callback is set.
    virtual void EndFrame() = 0;
};

class WindowLoop
{
public:
    // The callback receives the frame painter and the client rect. The
    // rect is what the backend reported at BeginFrame time, so a
    // callback never has to re-query the window.
    using PaintFn = std::function<void(IPainter&, const Rect&)>;

    WindowLoop(IWindow& window, IFrameSource& frames);
    ~WindowLoop();

    WindowLoop(const WindowLoop&) = delete;
    WindowLoop& operator=(const WindowLoop&) = delete;

    void SetPaint(PaintFn paint) { m_paint = std::move(paint); }

    // Asks the window for a repaint. The frame is opened on the next
    // pump, so several calls (and any OnPaint the backend delivers in
    // the same pump) coalesce into one frame.
    void Invalidate();

    // Pumps one message and paints at most one frame. Returns false when
    // the window signalled exit, which Run() turns into a stop.
    bool RunOne();

    // Runs until the window exits; returns the number of frames painted.
    int Run();

    int Frames() const { return m_frameCount; }

private:
    void PaintOnce();

    IWindow&      m_window;
    IFrameSource& m_frames;
    PaintFn       m_paint;
    bool          m_dirty      = false;
    int           m_frameCount = 0;
};

} // namespace ui
} // namespace air
