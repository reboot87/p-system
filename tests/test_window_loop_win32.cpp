// ============================================================
// AirUI - WindowLoop Win32 smoke (Windows only)
//
// The portable test (test_window_loop) proves the loop contract with a
// scripted IWindow. This one swaps in the real thing:
//   * a hidden window class whose WndProc forwards messages to
//     Win32Window (so OnPaint comes from a genuine WM_PAINT);
//   * a frame source that opens a GdiPainter on a 32bpp DIB and blits
//     the result to the window, i.e. the same open/draw/present shape a
//     Skia window shell would have;
//   * WindowLoop pumps actual messages until the first frame lands.
//
// It asserts the frame count, the pixels the painter wrote, and that a
// resize changes the client rect the loop reports. No Skia SDK needed:
// the point is the window/frame plumbing, not the rasteriser.
// ============================================================
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "airui/WindowLoop.h"
#include "airui/types.h"

#include "internal/GdiPainter.h"
#include "internal/Win32Window.h"

#include <cstdint>
#include <cstdio>
#include <memory>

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

Win32Window* g_window = nullptr;
int          g_paintMessages = 0;

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    // Forward first: WM_PAINT must reach the bridge so the loop hears
    // about it, exactly like a host forwarding PumpEvent.
    if (g_window) g_window->PumpEvent(msg, wp, lp);

    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);   // validates the update region
        (void)dc;                         // presentation happens in EndFrame
        EndPaint(hwnd, &ps);
        ++g_paintMessages;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// One frame = a memory DIB plus a GdiPainter over it. EndFrame blits
// the DIB to the window, so the loop sees a real present step.
class DibFrameSource : public IFrameSource
{
public:
    explicit DibFrameSource(HWND hwnd) : m_hwnd(hwnd) {}
    ~DibFrameSource() override { Release(); }

    IPainter* BeginFrame(const Rect& client) override
    {
        if (!Ensure(client.Width(), client.Height())) return nullptr;
        ++begins;
        m_lastClient = client;
        m_painter = std::make_unique<GdiPainter>(m_dc);
        return m_painter.get();
    }

    void EndFrame() override
    {
        m_painter.reset();                 // GdiPainter deletes its HFONTs
        ++ends;
        HDC dc = GetDC(m_hwnd);
        if (dc) {
            BitBlt(dc, 0, 0, m_w, m_h, m_dc, 0, 0, SRCCOPY);
            ReleaseDC(m_hwnd, dc);
        }
    }

    // DIB is 32bpp BI_RGB, top-down: bytes are B,G,R,0, so the 32-bit
    // word reads 0x00RRGGBB for a COLORREF of 0x00BBGGRR.
    uint32_t Pixel(int x, int y) const
    {
        if (!m_bits || x < 0 || y < 0 || x >= m_w || y >= m_h) return 0;
        return m_bits[static_cast<size_t>(y) * m_w + x];
    }

    Rect lastClient() const { return m_lastClient; }
    int  begins = 0;
    int  ends = 0;

private:
    bool Ensure(int w, int h)
    {
        if (m_dc && w == m_w && h == m_h) return true;
        if (w <= 0 || h <= 0) return false;
        Release();

        HDC screen = GetDC(nullptr);
        m_dc = CreateCompatibleDC(screen);
        ReleaseDC(nullptr, screen);
        if (!m_dc) return false;

        BITMAPINFO bi{};
        bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth       = w;
        bi.bmiHeader.biHeight      = -h;      // top-down
        bi.bmiHeader.biPlanes      = 1;
        bi.bmiHeader.biBitCount    = 32;
        bi.bmiHeader.biCompression = BI_RGB;

        void* bits = nullptr;
        m_bmp = CreateDIBSection(m_dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!m_bmp || !bits) { Release(); return false; }

        m_old  = SelectObject(m_dc, m_bmp);
        m_bits = static_cast<uint32_t*>(bits);
        m_w = w;
        m_h = h;
        return true;
    }

    void Release()
    {
        m_painter.reset();
        if (m_dc && m_old) SelectObject(m_dc, m_old);
        m_old = nullptr;
        m_bits = nullptr;
        m_w = m_h = 0;
        if (m_bmp) { DeleteObject(m_bmp); m_bmp = nullptr; }
        if (m_dc)  { DeleteDC(m_dc);      m_dc  = nullptr; }
    }

    HWND m_hwnd = nullptr;
    HDC  m_dc = nullptr;
    HBITMAP m_bmp = nullptr;
    HGDIOBJ m_old = nullptr;
    uint32_t* m_bits = nullptr;
    int m_w = 0, m_h = 0;
    Rect m_lastClient{};
    std::unique_ptr<GdiPainter> m_painter;
};

// DIB is 32bpp BI_RGB, so the 32-bit word is 0x00RRGGBB while the
// painter takes a COLORREF (0x00BBGGRR): compare after swapping R/B.
uint32_t RgbWord(Color c)
{
    return ((c & 0xFFu) << 16) | (c & 0xFF00u) | ((c >> 16) & 0xFFu);
}

// Pump until `want` frames were painted or the budget runs out. The
// loop is driven by real messages; UpdateWindow forces the pending WM_PAINT
// through even though the smoke window is not on screen.
int PumpUntil(WindowLoop& loop, HWND hwnd, int want, int budgetMs = 2000)
{
    for (int spent = 0; spent < budgetMs; ++spent) {
        loop.RunOne();
        UpdateWindow(hwnd);          // synchronous WM_PAINT for the dirty region
        if (loop.Frames() >= want) return loop.Frames();
        Sleep(1);
    }
    return loop.Frames();
}

} // namespace

int main()
{
    const wchar_t* kClass = L"AirUIWindowLoopSmoke";

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = GetModuleHandleW(nullptr);
    wc.hCursor       = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW);   // IDC_* is a MAKEINTRESOURCEA macro
    wc.lpszClassName = kClass;
    if (!RegisterClassExW(&wc)) {
        std::printf("FAIL: RegisterClassExW (%lu)\n", GetLastError());
        return 1;
    }

    // Visible but far off-screen: a hidden window does not reliably get
    // WM_PAINT, and showing it in place would flash during a CI run.
    HWND hwnd = CreateWindowExW(0, kClass, L"window loop smoke",
                                WS_OVERLAPPEDWINDOW, -4000, -4000, 260, 180,
                                nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) {
        std::printf("FAIL: CreateWindowExW (%lu)\n", GetLastError());
        UnregisterClassW(kClass, wc.hInstance);
        return 1;
    }
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);

    Win32Window window(hwnd);
    g_window = &window;
    DibFrameSource frames(hwnd);

    {
        WindowLoop loop(window, frames);
        loop.SetPaint([](IPainter& p, const Rect& client) {
            p.FillRect(client, 0x00112233);
            p.FillRound(Rect{ 10, 10, 60, 40 }, 6, 0x00445566);
        });

        loop.Invalidate();                        // InvalidateRect -> WM_PAINT
        Check(PumpUntil(loop, hwnd, 1) == 1, "first frame is painted");
        Check(g_paintMessages >= 1, "OnPaint came from a real WM_PAINT");
        Check(frames.begins == 1 && frames.ends == 1,
              "one Begin/End pair for the first frame");
        Check(frames.lastClient().Width() > 0 && frames.lastClient().Height() > 0,
              "frame sees a non-empty client rect");

        // Background fill at a corner no other primitive touches.
        Check(frames.Pixel(1, 1) == RgbWord(0x00112233),
              "GdiPainter wrote the background into the frame DIB");
        Check(frames.Pixel(30, 25) == RgbWord(0x00445566),
              "rounded fill landed inside the client");

        // Resize: the loop must re-read ClientSize for the next frame.
        RECT before{};
        GetClientRect(hwnd, &before);
        SetWindowPos(hwnd, nullptr, 0, 0, 320, 240,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        RECT after{};
        GetClientRect(hwnd, &after);
        const int afterW = after.right - after.left;
        const int afterH = after.bottom - after.top;

        loop.Invalidate();
        Check(PumpUntil(loop, hwnd, 2) == 2, "second frame after resize");
        Check(afterW != before.right - before.left,
              "the resize actually changed the client width");
        Check(frames.lastClient().Width() == afterW &&
              frames.lastClient().Height() == afterH,
              "resized frame uses the new client size");
        Check(frames.Pixel(1, 1) == RgbWord(0x00112233),
              "background still fills the resized frame");
    }

    g_window = nullptr;
    DestroyWindow(hwnd);
    UnregisterClassW(kClass, wc.hInstance);

    if (g_failures == 0) {
        std::printf("PASS\n");
        return 0;
    }
    std::printf("FAILED: %d check(s)\n", g_failures);
    return 1;
}
