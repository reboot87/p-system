#include "internal/Controls.h"
#include "internal/Canvas.h"
#include "internal/Gfx.h"
#include "airui/ShellCore.h"
#include "airui/Theme.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <memory>
#include <unordered_map>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dwmapi.lib")

namespace air {
namespace ui {

// ============================================================
// 输入框辅助
// ============================================================
void SetEditMargins(HWND edit, int left, int right)
{
    if (!edit) return;
    SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                 MAKELPARAM(left, right));
}

void ClearEditText(HWND edit)
{
    if (!edit || !IsWindow(edit)) return;
    SendMessageW(edit, EM_SETSEL, 0, -1);
    SendMessageW(edit, EM_REPLACESEL, FALSE, (LPARAM)L"");
}

void MoveCaretToEnd(HWND edit)
{
    if (!edit || !IsWindow(edit)) return;
    int len = GetWindowTextLengthW(edit);
    SendMessageW(edit, EM_SETSEL, len, len);
}

std::wstring GetEditText(WindowHandle editHandle)
{
    HWND edit = reinterpret_cast<HWND>(editHandle);
    if (!edit || !IsWindow(edit)) return std::wstring();
    // 跨进程读 EDIT 必须走 WM_GETTEXT；GetWindowTextW 会读到陈旧 caption
    LRESULT len = SendMessageW(edit, WM_GETTEXTLENGTH, 0, 0);
    if (len <= 0) return std::wstring();
    std::wstring s((size_t)len + 1, L'\0');
    SendMessageW(edit, WM_GETTEXT, (WPARAM)(len + 1), (LPARAM)&s[0]);
    s.resize((size_t)len);
    return s;
}

// ============================================================
// 按钮
// ============================================================
namespace {

struct BtnState
{
    BtnStyle style   = BtnStyle::Primary;
    bool     hover   = false;
    bool     pressed = false;
};

// 按钮状态按窗口句柄归本对象所有。旧实现把裸指针挂在 SetPropW 上，
// 所有权散落在 AttachButton / WM_NCDESTROY / DetachButton 三处；改用
// map 后只有 erase 一处释放，窗口销毁或显式 detach 都不会漏。
class ButtonStates
{
public:
    BtnState* Attach(HWND hwnd, BtnStyle style)
    {
        auto& state = m_states[hwnd];
        if (!state) state = std::make_unique<BtnState>();
        state->style = style;
        return state.get();
    }

    BtnState* Find(HWND hwnd) const
    {
        auto it = m_states.find(hwnd);
        return it == m_states.end() ? nullptr : it->second.get();
    }

    void Detach(HWND hwnd) { m_states.erase(hwnd); }

private:
    std::unordered_map<HWND, std::unique_ptr<BtnState>> m_states;
};

// 只在 UI 线程访问（子类化过程与 Attach/Detach 同线程），无需加锁。
ButtonStates& Buttons()
{
    static ButtonStates states;
    return states;
}

BtnState* BtnOf(HWND h) { return Buttons().Find(h); }

LRESULT CALLBACK BtnProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                         UINT_PTR idSub, DWORD_PTR)
{
    BtnState* s = BtnOf(hwnd);
    if (!s) return DefSubclassProc(hwnd, msg, wParam, lParam);

    switch (msg) {
    case WM_MOUSEMOVE:
        if (!s->hover) {
            s->hover = true;
            InvalidateRect(hwnd, nullptr, TRUE);
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
        }
        break;
    case WM_MOUSELEAVE:
        if (s->hover || s->pressed) {
            s->hover = s->pressed = false;
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        break;
    case WM_LBUTTONDOWN:
        s->pressed = true;
        InvalidateRect(hwnd, nullptr, TRUE);
        break;
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        if (s->pressed) {
            s->pressed = false;
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        break;
    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, &BtnProc, idSub);
        Buttons().Detach(hwnd);
        break;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

} // namespace

void AttachButton(HWND button, BtnStyle style)
{
    if (!button || !IsWindow(button)) return;
    BtnState* s = BtnOf(button);
    if (!s) {
        s = Buttons().Attach(button, style);
        SetWindowSubclass(button, &BtnProc, 0xB1, 0);
    }
    s->style = style;
}

void DetachButton(HWND button)
{
    if (!button || !IsWindow(button)) return;
    RemoveWindowSubclass(button, &BtnProc, 0xB1);
    Buttons().Detach(button);
}

bool IsButtonHover(HWND button)
{
    BtnState* s = BtnOf(button);
    return s && s->hover;
}

bool IsButtonPressed(HWND button)
{
    BtnState* s = BtnOf(button);
    return s && s->pressed;
}

BtnStyle ButtonStyleOf(HWND button)
{
    BtnState* s = BtnOf(button);
    return s ? s->style : BtnStyle::Primary;
}

void DrawButton(HDC dc, const Rect& rc, const wchar_t* text,
                const Fonts& fonts, FontRole role,
                BtnStyle style, bool hover, bool pressed, bool disabled)
{
    const Palette& p = Pal();
    const Rect& r = rc;
    Canvas g(dc, fonts);

    switch (style) {
    case BtnStyle::Primary: {
        Color fill = p.primary;
        if (disabled)      fill = p.border;
        else if (pressed)  fill = p.primaryDown;
        else if (hover)    fill = p.primaryHover;
        g.FillRound(r, fill, Mx().radiusMd);
        g.Text(r, text, role, p.textInverse,
               dt::SingleLine | dt::Center | dt::VCenter | dt::NoPrefix);
        break;
    }
    case BtnStyle::Secondary: {
        // 与 core 的 widgets::Button::Paint 保持一致：悬停同时改描边和
        // 文字颜色，只换底色在浅色主题下几乎看不出来。
        Color fill = pressed ? p.selectFill : (hover ? p.active : p.surface);
        Color line = pressed ? p.primaryDown
                                : (hover ? p.primary : p.border);
        g.FillRound(r, fill, Mx().radiusMd);
        g.Stroke(r, disabled ? p.border : line, Mx().radiusMd);
        g.Text(r, text, role,
               disabled ? p.textDisabled
                        : ((hover || pressed) ? p.primaryText : p.textSub),
               dt::SingleLine | dt::Center | dt::VCenter | dt::NoPrefix);
        break;
    }
    case BtnStyle::Danger: {
        Color fill = pressed ? p.errorSoft : (hover ? p.errorSoft : p.surface);
        Color line = (hover || pressed) ? p.error : p.errorBorder;
        g.FillRound(r, fill, Mx().radiusMd);
        g.Stroke(r, disabled ? p.border : line, Mx().radiusMd);
        g.Text(r, text, role, disabled ? p.textDisabled : p.errorText,
               dt::SingleLine | dt::Center | dt::VCenter | dt::NoPrefix);
        break;
    }
    case BtnStyle::Ghost: {
        if (hover) g.FillRound(r, p.primarySoft, Mx().radiusMd);
        g.Text(r, text, role, disabled ? p.textDisabled : p.primaryText,
               dt::SingleLine | dt::Center | dt::VCenter | dt::NoPrefix);
        break;
    }
    }
}

// ============================================================
// hover 跟踪
// ============================================================
namespace hover {

bool OnMouseMove(HWND hwnd, bool& state)
{
    TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
    TrackMouseEvent(&tme);
    if (state) return false;
    state = true;
    return true;
}

bool OnMouseLeave(HWND, bool& state)
{
    if (!state) return false;
    state = false;
    return true;
}

} // namespace hover

// ============================================================
// NavBar
// ============================================================
void NavBar::SetGroups(std::vector<NavGroup> groups)
{
    m_groups = std::move(groups);
    RebuildRects();
}

void NavBar::Layout(const Rect& side)
{
    m_side = side;
    RebuildRects();
}

void NavBar::RebuildRects()
{
    m_items.clear();
    m_groupsRect.clear();

    // 与 ShellCore 预览共用同一套布局算法，只换参数（紧凑预设）。
    // 以前这里是手抄的一份，改了间距就会和 core 的命中矩形对不上。
    std::vector<NavLayoutGroup> view;
    view.reserve(m_groups.size());
    for (auto& g : m_groups) {
        NavLayoutGroup lg;
        lg.hasTitle = !g.title.empty();
        for (auto& it : g.items) lg.itemIds.push_back(it.id);
        view.push_back(std::move(lg));
    }

    const NavLayout lay = ComputeNavLayout(m_side, view, Mx(), CompactNavStyle());
    m_contentH = lay.contentH;

    // 标题 / 条目按同一遍历顺序回填（算法保证一一对应）。
    size_t ii = 0;
    for (size_t gi = 0; gi < m_groups.size(); ++gi) {
        NavGroup& g = m_groups[gi];
        if (!g.title.empty() && gi < lay.titleRects.size()) {
            GroupRect gr;
            gr.title = g.title;
            gr.rc    = lay.titleRects[gi];
            m_groupsRect.push_back(gr);
        }
        for (auto& it : g.items) {
            if (ii >= lay.itemRects.size()) break;
            ItemRect ir;
            ir.id       = it.id;
            ir.disabled = it.disabled;
            ir.rc       = lay.itemRects[ii++];
            m_items.push_back(ir);
        }
    }
}

void NavBar::Paint(DeviceContextHandle dc, const Fonts& fonts)
{
    if (m_side.right <= m_side.left) return;

    const Palette& p = Pal();
    const Metrics& m = Mx();
    Canvas g(dc, fonts);

    // 侧栏底色 + 右侧分隔线
    g.Fill(m_side, p.sidebar);
    g.VLine(m_side.right - 1, m_side.top, m_side.bottom, p.sidebarLine);

    // 分组标题
    for (auto& gr : m_groupsRect) {
        g.Text(gr.rc, gr.title, FontRole::Meta, RGB(143, 149, 158),
               dt::SingleLine | dt::Left | dt::VCenter);
    }

    // 条目
    int idx = 0;
    for (auto& grp : m_groups) {
        for (auto& it : grp.items) {
            if (idx >= (int)m_items.size()) break;
            const ItemRect& ir = m_items[idx++];

            bool active = (it.id == m_active) && !it.disabled;
            bool hot    = (it.id == m_hoverId) && !it.disabled;

            if (active)      g.FillRound(ir.rc, p.selectFill, 6);
            else if (hot)    g.FillRound(ir.rc, p.active, 6);

            // 图标
            Rect rcIc = { ir.rc.left + 12, ir.rc.top,
                          ir.rc.left + 34, ir.rc.bottom };
            Color icTx = it.disabled ? p.textDisabled
                                      : (active ? p.primary : RGB(90, 98, 112));
            g.Text(rcIc, it.glyph, FontRole::Icon, icTx,
                   dt::SingleLine | dt::Center | dt::VCenter | dt::NoPrefix);

            // 文本（右侧留出角标空间）
            int textRight = ir.rc.right - 10;
            if (!it.badge.empty()) textRight -= 52;
            Rect rcTx = { ir.rc.left + 40, ir.rc.top, textRight, ir.rc.bottom };
            Color txCol = it.disabled ? p.textDisabled
                                       : (active ? p.primaryText : p.text);
            g.Text(rcTx, it.label,
                   active ? FontRole::Title : FontRole::Body,
                   txCol,
                   dt::SingleLine | dt::Left | dt::VCenter |
                   dt::EndEllipsis | dt::NoPrefix);

            // 角标
            if (!it.badge.empty()) {
                int bw = g.MeasureWidth(it.badge, FontRole::Meta) + 14;
                Rect rcB = { ir.rc.right - 8 - bw, ir.rc.top + 8,
                             ir.rc.right - 8, ir.rc.top + 24 };
                Color bg, tx;
                if (it.disabled) {
                    bg = RGB(239, 241, 244); tx = RGB(143, 149, 158);
                } else if (it.badgeOk) {
                    bg = p.okSoft; tx = p.okText;
                } else if (active) {
                    bg = p.selectRing; tx = p.primaryText;
                } else {
                    bg = RGB(239, 241, 244); tx = RGB(143, 149, 158);
                }
                g.FillRound(rcB, bg, 8);
                g.Text(rcB, it.badge, FontRole::Meta, tx,
                       dt::SingleLine | dt::Center | dt::VCenter |
                       dt::NoPrefix);
            }
        }
    }
}

int NavBar::HitTest(Point pt) const
{
    for (auto& ir : m_items)
        if (!ir.rc.Empty() && ir.rc.Contains(pt)) return ir.id;
    return -1;
}

bool NavBar::OnMouseMove(Point pt)
{
    int id = HitTest(pt);
    if (id == m_hoverId) return false;
    m_hoverId = id;
    return true;
}

bool NavBar::OnMouseLeave()
{
    if (m_hoverId == -1) return false;
    m_hoverId = -1;
    return true;
}

bool NavBar::IsDisabled(int id) const
{
    for (auto& g : m_groups)
        for (auto& it : g.items)
            if (it.id == id) return it.disabled;
    return true;
}

void NavBar::SetBadge(int id, const std::wstring& text, bool ok)
{
    for (auto& g : m_groups)
        for (auto& it : g.items)
            if (it.id == id) {
                it.badge   = text;
                it.badgeOk = ok;
                return;
            }
}

// ============================================================
// PaintDC
// ============================================================
void BackBuffer::Release()
{
    HDC dc = reinterpret_cast<HDC>(mem);
    if (dc) {
        if (old) SelectObject(dc, reinterpret_cast<HGDIOBJ>(old));
        old = nullptr;
    }
    if (bmp) { DeleteObject(reinterpret_cast<HGDIOBJ>(bmp)); bmp = nullptr; }
    if (dc) { DeleteDC(dc); mem = nullptr; }
    w = h = 0;
}

PaintDC::PaintDC(HWND hwnd, bool useBackBuffer, BackBuffer* cache)
    : m_hwnd(hwnd), m_cache(cache)
{
    m_wdc = BeginPaint(hwnd, &m_ps);
    m_began = true;
    RECT client = {};
    GetClientRect(hwnd, &client);
    m_client = Rect{ client.left, client.top, client.right, client.bottom };

    // BeginPaint hands back exactly the region that changed. Honour it:
    // the caller (Shell::Paint) clips to this and we blit only this. A
    // whole-window invalidate leaves rcPaint == client, so the common
    // full-frame case is byte-for-byte what it was.
    m_update = m_client;
    if (m_ps.rcPaint.right > m_ps.rcPaint.left &&
        m_ps.rcPaint.bottom > m_ps.rcPaint.top) {
        const Rect paint{ static_cast<int>(m_ps.rcPaint.left),
                          static_cast<int>(m_ps.rcPaint.top),
                          static_cast<int>(m_ps.rcPaint.right),
                          static_cast<int>(m_ps.rcPaint.bottom) };
        m_update.left   = paint.left   > m_client.left   ? paint.left   : m_client.left;
        m_update.top    = paint.top    > m_client.top    ? paint.top    : m_client.top;
        m_update.right  = paint.right  < m_client.right  ? paint.right  : m_client.right;
        m_update.bottom = paint.bottom < m_client.bottom ? paint.bottom : m_client.bottom;
    }
    if (m_update.right <= m_update.left || m_update.bottom <= m_update.top)
        m_update = m_client;

    int w = m_client.right, h = m_client.bottom;
    if (!useBackBuffer || w <= 0 || h <= 0) return;

    if (m_cache) {
        bool fresh = false;
        // Reuse the window's buffer when the size still matches. Growth
        // and DPI changes take the slow path below.
        if (!(m_cache->mem && m_cache->bmp && m_cache->w == w && m_cache->h == h)) {
            m_cache->Release();
            m_cache->mem = CreateCompatibleDC(m_wdc);
            m_cache->bmp = CreateCompatibleBitmap(m_wdc, w, h);
            if (m_cache->mem && m_cache->bmp) {
                HDC cacheDc = reinterpret_cast<HDC>(m_cache->mem);
                m_cache->old = SelectObject(cacheDc,
                                            reinterpret_cast<HGDIOBJ>(m_cache->bmp));
                m_cache->w = w;
                m_cache->h = h;
                fresh = true;
            } else {
                m_cache->Release();
            }
        }
        m_mem = reinterpret_cast<HDC>(m_cache->mem);
        m_bmp = reinterpret_cast<HBITMAP>(m_cache->bmp);
        m_old = reinterpret_cast<HGDIOBJ>(m_cache->old);
        if (fresh && m_mem && m_bmp) {
            // Only a brand-new DDB has undefined contents, so fill the
            // whole buffer once (a later partial paint may present an area
            // this first WM_PAINT never touched). A reused buffer still
            // holds the previous frame, which is a safe backdrop for
            // anything a page leaves transparent -- and skipping this fill
            // removes the last full-area GDI work from every frame.
            RECT all = { 0, 0, w, h };
            gfx::Brush bgBrush(Pal().bg);
            FillRect(m_mem, &all, bgBrush);
        }
        return;
    }

    m_mem = CreateCompatibleDC(m_wdc);
    m_bmp = CreateCompatibleBitmap(m_wdc, w, h);
    if (m_mem && m_bmp) {
        m_old = SelectObject(m_mem, m_bmp);
        // A Device-Dependent Bitmap arrives with UNDEFINED contents. Any
        // pixel the active backend leaves transparent is AlphaBlended
        // against whatever was in here, so a partially covered frame used
        // to present as black noise for a moment. Pre-fill with the theme
        // background: transparency then degrades to the correct colour
        // instead of garbage.
        gfx::Brush bgBrush(Pal().bg);
        RECT upd = { m_update.left, m_update.top, m_update.right,
                     m_update.bottom };
        FillRect(m_mem, &upd, bgBrush);
    }
}

PaintDC::~PaintDC()
{
    // The cache path hands ownership back to the owner; only the
    // allocate-per-frame path destroys the objects it made here.
    if (!m_cache) {
        if (m_mem) {
            if (m_old) SelectObject(m_mem, m_old);
            if (m_bmp) DeleteObject(m_bmp);
            DeleteDC(m_mem);
        }
    }
    m_mem = nullptr;
    m_bmp = nullptr;
    m_old = nullptr;
    if (m_began) EndPaint(m_hwnd, &m_ps);
}

void PaintDC::Flush()
{
    if (m_flushed || !m_began) return;
    if (m_mem && m_wdc) {
        // Blit only what changed. The BeginPaint DC is itself clipped to
        // the true update region, so a bounding-box copy can never spill
        // onto anything that was still valid.
        const Rect& u = m_update;
        BitBlt(m_wdc, u.left, u.top, u.right - u.left, u.bottom - u.top,
               m_mem, u.left, u.top, SRCCOPY);
    }
    m_flushed = true;
}

// ============================================================
// 列表工具 / 空状态
// ============================================================
namespace list {

int ItemFromPoint(HWND listbox, POINT clientPt)
{
    DWORD pos = (DWORD)SendMessageW(listbox, LB_ITEMFROMPOINT, 0,
                                    MAKELPARAM(clientPt.x, clientPt.y));
    if (HIWORD(pos)) return -1;   // 点在条目之外
    return (int)LOWORD(pos);
}

} // namespace list

void DrawEmptyState(HDC dc, const Rect& rc, const Fonts& fonts,
                    const EmptyState& state)
{
    const Palette& p = Pal();
    int midY = rc.top + (rc.bottom - rc.top) / 2;
    Canvas g(dc, fonts);

    Rect rcT = { rc.left, midY - 72, rc.right, midY - 40 };
    g.Text(rcT, state.title, FontRole::Section, p.text,
           dt::SingleLine | dt::Center | dt::VCenter | dt::NoPrefix);

    if (!state.steps.empty()) {
        Rect rcS = { rc.left + 24, rcT.bottom + 4, rc.right - 24,
                     rcT.bottom + 94 };
        g.Text(rcS, state.steps, FontRole::Body, p.textSub,
               dt::Center | dt::VCenter | dt::ExternalLeading |
               dt::NoPrefix);
    }

    if (!state.foot.empty()) {
        Rect rcF = { rc.left, midY + 40, rc.right, midY + 60 };
        g.Text(rcF, state.foot, FontRole::Meta, p.textFaint,
               dt::SingleLine | dt::Center | dt::NoPrefix);
    }
}

// ============================================================
// DWM 外壳
// ============================================================
void ApplyDwmFrame(HWND hwnd)
{
    // Win10：1px 扩展边框 → 阴影；Win11：圆角偏好
    MARGINS margins = { 0, 0, 1, 0 };
    DwmExtendFrameIntoClientArea(hwnd, &margins);

    INT pref = 2;   // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/,
                          &pref, sizeof(pref));

    // 强制重算 NC 区，确保 WM_NCCALCSIZE 在首次显示前生效
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                 SWP_FRAMECHANGED);
}

} // namespace ui
} // namespace air
