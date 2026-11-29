// ============================================================
// AirUI - WindowLoop test (platform-free)
//
// Drives WindowLoop with a scripted IWindow and a recording frame
// source. This is the contract a Skia (or X11 / Wayland / Cocoa)
// window shell has to satisfy, so it is asserted without any
// platform header and runs on Windows, Linux and macOS:
//   * one redraw request becomes exactly one frame;
//   * several paint notifications between pumps coalesce;
//   * the callback sees the client rect the backend reported;
//   * a zero-sized client or a backend that cannot open a frame is
//     skipped (no EndFrame, no frame count);
//   * the loop stops when PumpOne signals exit;
//   * the loop drops its paint handler when destroyed.
// ============================================================
#include "airui/PaintRecorder.h"
#include "airui/WindowLoop.h"
#include "airui/hal.h"
#include "airui/types.h"

#include <cstdio>
#include <deque>
#include <functional>
#include <utility>

using namespace air::ui;

namespace {

int g_failures = 0;

void Check(bool ok, const char* what)
{
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++g_failures;
    } else {
        std::printf("PASS: %s\n", what);
    }
}

// A backend stand-in: the script is the message queue. Each PumpOne
// step is one "message"; an empty queue means the loop must exit.
class ScriptedWindow : public IWindow
{
public:
    // ---- script ----
    void Queue(std::function<void()> step) { m_script.push_back(std::move(step)); }
    void Resize(int w, int h) { m_size = Size{ w, h }; }

    // A backend would do this from WM_PAINT; the bool stands for the
    // pending update region so a duplicated message is harmless.
    void DeliverPendingPaint()
    {
        if (!m_paintPending) return;
        m_paintPending = false;
        FirePaint();
    }
    // Same notification without the pending-region guard, so a test can
    // deliver two notifications inside one pump.
    void FirePaint()
    {
        if (m_onPaint) m_onPaint();
    }

    bool HasPaintHandler() const { return static_cast<bool>(m_onPaint); }
    int  redraws = 0;

    // ---- IWindow ----
    void SetTitle(const std::wstring&) override {}
    void SetMinSize(int, int) override {}
    void Show() override {}
    int PumpOne() override
    {
        if (m_script.empty()) return 1;          // end of script -> exit
        std::function<void()> step = std::move(m_script.front());
        m_script.pop_front();
        step();
        return 0;
    }
    void RequestRedraw() override { ++redraws; m_paintPending = true; }
    Size ClientSize() const override { return m_size; }

    void SetCaptionBadge(const std::wstring&, bool) override {}
    void SetCaptionSubtitle(const std::wstring&) override {}
    void SetStatus(const std::wstring&, bool) override {}
    void SetStatusExtra(const std::wstring&) override {}
    void SetNavBadge(int, const std::wstring&, bool) override {}

    void OnMouseMove(std::function<void(Point)>) override {}
    void OnMouseDown(std::function<void(Point, int)>) override {}
    void OnMouseUp(std::function<void(Point, int)>) override {}
    void OnWheel(std::function<void(Point, float)>) override {}
    void OnKeyDown(std::function<void(int, bool, bool)>) override {}
    void OnResized(std::function<void(Rect)>) override {}
    void OnPaint(std::function<void()> cb) override { m_onPaint = std::move(cb); }

    void OnMinimize(std::function<void()>) override {}
    void OnMaximizeRestore(std::function<void()>) override {}
    void OnClose(std::function<void()>) override {}

private:
    std::deque<std::function<void()>> m_script;
    Size m_size{ 80, 40 };
    bool m_paintPending = false;
    std::function<void()> m_onPaint;
};

class RecordingSource : public IFrameSource
{
public:
    IPainter* BeginFrame(const Rect& client) override
    {
        ++begins;
        lastClient = client;
        if (fail) return nullptr;
        rec.Clear();
        return &rec;
    }
    void EndFrame() override { ++ends; }

    PaintRecorder rec;
    Rect lastClient{};
    int  begins = 0;
    int  ends = 0;
    bool fail = false;
};

void SameRect(const Rect& r, int w, int h, const char* what)
{
    Check(r.left == 0 && r.top == 0 && r.Width() == w && r.Height() == h, what);
}

} // namespace

int main()
{
    // ---- one request -> one frame, and the callback gets the client ----
    {
        ScriptedWindow win;
        RecordingSource src;
        WindowLoop loop(win, src);
        loop.SetPaint([](IPainter& p, const Rect& r) {
            p.FillRect(r, 0x102030);
        });

        loop.Invalidate();
        win.Queue([&win] { win.DeliverPendingPaint(); });
        const int frames = loop.Run();

        Check(frames == 1, "one request paints one frame");
        Check(src.begins == 1 && src.ends == 1, "one Begin/End pair per frame");
        Check(src.rec.Count(PaintOpKind::FillRect) == 1,
              "paint callback reaches the frame painter");
        SameRect(src.lastClient, 80, 40, "client rect comes from IWindow::ClientSize");
        Check(win.redraws == 1, "Invalidate forwards RequestRedraw");
    }

    // ---- repeated notifications inside one pump coalesce ----
    {
        ScriptedWindow win;
        RecordingSource src;
        {
            WindowLoop loop(win, src);
            loop.Invalidate();
            win.Queue([&win] {
                win.FirePaint();
                win.FirePaint();
            });
            Check(loop.Run() == 1, "two paint notifications coalesce into one frame");
        }
    }

    // ---- a backend-initiated repaint (resize / expose) paints too ----
    {
        ScriptedWindow win;
        RecordingSource src;
        WindowLoop loop(win, src);
        loop.SetPaint([](IPainter& p, const Rect& r) { p.FillRect(r, 0x102030); });

        win.Queue([&win] { win.FirePaint(); });   // no Invalidate() first
        Check(loop.Run() == 1, "backend OnPaint paints without a host request");
        SameRect(src.lastClient, 80, 40, "OnPaint frame uses the client rect");
    }

    // ---- zero-sized client is skipped ----
    {
        ScriptedWindow win;
        RecordingSource src;
        win.Resize(0, 0);
        WindowLoop loop(win, src);
        loop.Invalidate();
        win.Queue([&win] { win.DeliverPendingPaint(); });
        Check(loop.Run() == 0, "empty client rect paints nothing");
        Check(src.begins == 0 && src.ends == 0, "no Begin/End for an empty client");
    }

    // ---- a backend that cannot open a frame is skipped, then recovers ----
    {
        ScriptedWindow win;
        RecordingSource src;
        WindowLoop loop(win, src);
        loop.SetPaint([](IPainter& p, const Rect& r) { p.FillRect(r, 0x204060); });

        src.fail = true;
        loop.Invalidate();
        win.Queue([] {});                        // no paint notification needed
        Check(loop.Run() == 0, "failed BeginFrame skips the frame");
        Check(src.begins == 1 && src.ends == 0,
              "no EndFrame when BeginFrame failed");

        src.fail = false;
        loop.Invalidate();
        win.Queue([&win] { win.DeliverPendingPaint(); });
        Check(loop.Run() == 1, "next frame works after a failed one");
        SameRect(src.lastClient, 80, 40, "client rect after recovery");
    }

    // ---- size is re-read for every frame ----
    {
        ScriptedWindow win;
        RecordingSource src;
        WindowLoop loop(win, src);
        loop.SetPaint([](IPainter& p, const Rect& r) { p.FillRect(r, 0x304050); });

        win.Resize(50, 30);
        loop.Invalidate();
        win.Queue([&win] { win.DeliverPendingPaint(); });
        Check(loop.Run() == 1, "first frame after resize");
        SameRect(src.lastClient, 50, 30, "first frame uses the 50x30 client");

        win.Resize(90, 70);
        loop.Invalidate();
        win.Queue([&win] { win.DeliverPendingPaint(); });
        Check(loop.Run() == 2, "second frame after resize");
        SameRect(src.lastClient, 90, 70, "second frame uses the 90x70 client");
    }

    // ---- no paint callback still presents one (empty) frame ----
    {
        ScriptedWindow win;
        RecordingSource src;
        WindowLoop loop(win, src);
        loop.Invalidate();
        win.Queue([&win] { win.DeliverPendingPaint(); });
        Check(loop.Run() == 1, "frame is presented even without a paint callback");
        Check(src.rec.Ops().empty(), "no draw calls without a callback");
        Check(src.ends == 1, "EndFrame runs for an empty frame");
    }

    // ---- RunOne reports exit instead of looping forever ----
    {
        ScriptedWindow win;
        RecordingSource src;
        WindowLoop loop(win, src);
        Check(!loop.RunOne(), "RunOne returns false when PumpOne signals exit");
        Check(loop.Frames() == 0, "exit without paint leaves the frame count at 0");
    }

    // ---- destroying the loop drops its paint handler ----
    {
        ScriptedWindow win;
        RecordingSource src;
        {
            WindowLoop loop(win, src);
            Check(win.HasPaintHandler(), "loop installs an OnPaint handler");
        }
        Check(!win.HasPaintHandler(), "destroyed loop clears the OnPaint handler");
        win.FirePaint();                       // must not crash or paint
        Check(src.begins == 0, "stale paint notification is ignored");
    }

    if (g_failures == 0) {
        std::printf("PASS\n");
        return 0;
    }
    std::printf("FAILED: %d check(s)\n", g_failures);
    return 1;
}
