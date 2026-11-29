// ============================================================
// AirUI - WindowLoop.cpp (platform-free)
// ============================================================
#include "airui/WindowLoop.h"
#include "airui/types.h"

#include <utility>

namespace air {
namespace ui {

WindowLoop::WindowLoop(IWindow& window, IFrameSource& frames)
    : m_window(window), m_frames(frames)
{
    // The backend only reports "the client area is dirty"; the loop owns
    // when a frame is actually opened. Recording the request keeps the
    // paint callback and the frame lifetime in one place.
    m_window.OnPaint([this] { m_dirty = true; });
}

WindowLoop::~WindowLoop()
{
    // The window outlives the loop in every host we have, so drop the
    // handler instead of leaving a dangling capture behind.
    m_window.OnPaint({});
}

void WindowLoop::Invalidate()
{
    // Mark dirty first: a backend that synthesises the paint notification
    // from RequestRedraw() would otherwise clear the flag before the next
    // pump reads it.
    m_dirty = true;
    m_window.RequestRedraw();
}

bool WindowLoop::RunOne()
{
    if (m_window.PumpOne() != 0) return false;
    if (m_dirty) PaintOnce();
    return true;
}

int WindowLoop::Run()
{
    while (RunOne()) {}
    return m_frameCount;
}

void WindowLoop::PaintOnce()
{
    m_dirty = false;

    const Size size = m_window.ClientSize();
    const Rect client{ 0, 0, size.w, size.h };
    if (client.Empty()) return;   // minimised / zero-sized: nothing to present

    IPainter* painter = m_frames.BeginFrame(client);
    if (!painter) return;         // backend could not open a frame

    if (m_paint) m_paint(*painter, client);
    m_frames.EndFrame();
    ++m_frameCount;
}

} // namespace ui
} // namespace air
