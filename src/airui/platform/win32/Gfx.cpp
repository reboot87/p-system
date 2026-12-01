#include "internal/Gfx.h"
#include "internal/PaintFrame.h"
#include "airui/Theme.h"

#include <string>

namespace air {
namespace ui {
namespace gfx {

namespace {

// GDI 只认识原生矩形；在实现内部做一次逐字段复制，框架接口保持平台中立。
inline RECT ToNative(const Rect& r)
{
    return RECT{ r.left, r.top, r.right, r.bottom };
}

} // namespace

// ============================================================
// 填充 / 描边
// ============================================================
// When a PaintFrame is active all primitives go to the runtime
// selected backend. With no frame the original GDI code below runs
// unchanged, so the default renderer stays pixel-for-pixel identical.
void Fill(DeviceContextHandle dcHandle, const Rect& rc, Color color)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    if (PaintFrame* f = CurrentPaintFrame()) { f->GfxFill(rc, color); return; }
    Brush br(color);
    RECT r = ToNative(rc);
    ::FillRect(dc, &r, br);
}

void FillRound(DeviceContextHandle dcHandle, const Rect& rc, Color color, int radius)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    if (PaintFrame* f = CurrentPaintFrame()) {
        f->GfxFillRound(rc, color, radius); return;
    }
    Brush br(color);
    Pen   pen(0, 1, PS_NULL);
    UseBrush ub(dc, br);
    UsePen   up(dc, pen);
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, radius * 2, radius * 2);
}

void FillShape(DeviceContextHandle dcHandle, const Rect& rc, Color color, int radius)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    if (radius <= 0) Fill(dc, rc, color);
    else             FillRound(dc, rc, color, radius);
}

void Stroke(DeviceContextHandle dcHandle, const Rect& rc, Color color, int radius, int width)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    if (PaintFrame* f = CurrentPaintFrame()) {
        f->GfxStroke(rc, color, radius, width); return;
    }
    Pen pen(color, width);
    UsePen   up(dc, pen);
    UseBrush ub(dc, (HBRUSH)GetStockObject(NULL_BRUSH));
    if (radius <= 0) {
        // 直角：Rectangle 的右/下边为排他边界，边框自然落在矩形内侧
        int n = width < 1 ? 1 : width;
        int l = rc.left + n / 2;
        int t = rc.top + n / 2;
        int r = rc.right - n / 2;
        int b = rc.bottom - n / 2;
        if (r <= l) r = l + 1;
        if (b <= t) b = t + 1;
        Rectangle(dc, l, t, r, b);
    } else {
        // 圆角：GDI 的 RoundRect 描边以边界为中线，right/bottom 各 +1
        // 让 1px 边框完整落在矩形内侧，不侵蚀邻居像素
        RoundRect(dc, rc.left, rc.top, rc.right + 1, rc.bottom + 1,
                  radius * 2, radius * 2);
    }
}

void StrokeDashed(DeviceContextHandle dcHandle, const Rect& rc, Color color, int radius)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    if (PaintFrame* f = CurrentPaintFrame()) {
        f->GfxStrokeDashed(rc, color, radius); return;
    }
    Pen pen(color, 1, PS_DASH);
    UsePen   up(dc, pen);
    UseBrush ub(dc, (HBRUSH)GetStockObject(NULL_BRUSH));
    RoundRect(dc, rc.left, rc.top, rc.right + 1, rc.bottom + 1,
              radius * 2, radius * 2);
}

void HLine(DeviceContextHandle dcHandle, int x1, int x2, int y, Color color)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    if (PaintFrame* f = CurrentPaintFrame()) {
        f->GfxHLine(x1, x2, y, color); return;
    }
    Brush br(color);
    RECT r = ToNative(Rect{ x1, y, x2, y + 1 });
    ::FillRect(dc, &r, br);
}

void HLineDashed(DeviceContextHandle dcHandle, int x1, int x2, int y, Color color)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    if (PaintFrame* f = CurrentPaintFrame()) {
        f->GfxHLineDashed(x1, x2, y, color); return;
    }
    Pen pen(color, 1, PS_DASH);
    UsePen up(dc, pen);
    MoveToEx(dc, x1, y, nullptr);
    LineTo(dc, x2, y);
}

void VLine(DeviceContextHandle dcHandle, int x, int y1, int y2, Color color)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    if (PaintFrame* f = CurrentPaintFrame()) {
        f->GfxVLine(x, y1, y2, color); return;
    }
    Brush br(color);
    RECT r = ToNative(Rect{ x, y1, x + 1, y2 });
    ::FillRect(dc, &r, br);
}

void Dot(DeviceContextHandle dcHandle, int cx, int cy, int diameter, Color color)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    if (PaintFrame* f = CurrentPaintFrame()) {
        f->GfxDot(cx, cy, diameter, color); return;
    }
    Brush br(color);
    Pen   pen(0, 1, PS_NULL);
    UseBrush ub(dc, br);
    UsePen   up(dc, pen);
    int r = diameter / 2;
    Ellipse(dc, cx - r, cy - r, cx - r + diameter, cy - r + diameter);
}

void ProgressBar(DeviceContextHandle dcHandle, const Rect& rc, int pct, Color track,
                 Color colorNormal, Color colorWarn, Color colorHot)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    Fill(dc, rc, track);
    if (pct <= 0) return;
    if (pct > 100) pct = 100;
    Color c = (pct > 70) ? colorHot : (pct > 45) ? colorWarn : colorNormal;
    Rect fill = rc;
    fill.right = rc.left + (int)((rc.right - rc.left) * pct / 100.0);
    if (fill.right > rc.right) fill.right = rc.right;
    Fill(dc, fill, c);
}

// ============================================================
// 文本
// ============================================================
namespace {

HFONT NativeFont(FontHandle f) { return reinterpret_cast<HFONT>(f); }

// Opt-in per-call trace (AIRUI_PAINT_TRACE=1) of what the GDI path
// actually draws: font height, rect, and the extent GDI reports for the
// string. Mirrors the Skia backend's log so the two can be diffed.
void TraceText(DeviceContextHandle dcHandle, FontHandle font, const Rect& rc, const wchar_t* s)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    static const bool on = [] {
        wchar_t v[8] = {};
        return GetEnvironmentVariableW(L"AIRUI_PAINT_TRACE", v, 8) > 0;
    }();
    if (!on) return;
    static int budget = 200;
    if (budget-- <= 0) return;
    if (!dc || !s) return;

    wchar_t base[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH) == 0) return;
    const std::wstring path = std::wstring(base) + L"\\AireRecord\\gdi_font.log";
    FILE* fp = nullptr;
    _wfopen_s(&fp, path.c_str(), L"a");
    if (!fp) return;

    LOGFONTW lf{};
    if (font) GetObjectW(NativeFont(font), sizeof(lf), &lf);
    SIZE sz{};
    GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
    std::string narrow;
    for (const wchar_t* p = s; *p; ++p)
        narrow += (*p < 128) ? static_cast<char>(*p) : '?';
    fprintf(fp, "[text] h=%d rect=%ld,%ld..%ld,%ld w=%d | %s\n",
            (int)lf.lfHeight, rc.left, rc.top, rc.right, rc.bottom,
            (int)sz.cx, narrow.c_str());
    fclose(fp);
}

} // namespace

void Text(DeviceContextHandle dcHandle, FontHandle font, Color color, const Rect& rc,
          const wchar_t* s, UINT format)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    if (!s) return;
    if (PaintFrame* f = CurrentPaintFrame()) {
        f->GfxText(NativeFont(font), color, rc, s, format); return;
    }
    RECT r = ToNative(rc);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, static_cast<COLORREF>(color));
    UseFont uf(dc, NativeFont(font));
    TraceText(dc, font, rc, s);
    DrawTextW(dc, s, -1, &r, format);
}

void Text(DeviceContextHandle dcHandle, FontHandle font, Color color, const Rect& rc,
          const std::wstring& s, UINT format)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    Text(dc, font, color, rc, s.c_str(), format);
}

void TextRow(DeviceContextHandle dcHandle, FontHandle font, Color color, const Rect& rc,
             const std::wstring& s, UINT extra)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    Text(dc, font, color, rc, s,
         DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS | extra);
}

void TextRowRight(DeviceContextHandle dcHandle, FontHandle font, Color color, const Rect& rc,
                  const std::wstring& s, UINT extra)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    Text(dc, font, color, rc, s,
         DT_SINGLELINE | DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS | extra);
}

void TextRowCenter(DeviceContextHandle dcHandle, FontHandle font, Color color, const Rect& rc,
                   const std::wstring& s, UINT extra)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    Text(dc, font, color, rc, s,
         DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | extra);
}

void TextBlock(DeviceContextHandle dcHandle, FontHandle font, Color color, const Rect& rc,
               const std::wstring& s, UINT extra)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    Text(dc, font, color, rc, s,
         DT_WORDBREAK | DT_END_ELLIPSIS | DT_LEFT | extra);
}

int MeasureWidth(DeviceContextHandle dcHandle, FontHandle font, const wchar_t* s, int len)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    if (!s) return 0;
    if (len < 0) len = (int)wcslen(s);
    if (len == 0) return 0;
    UseFont uf(dc, NativeFont(font));
    SIZE sz{};
    GetTextExtentPoint32W(dc, s, len, &sz);
    return sz.cx;
}

int MeasureWidth(DeviceContextHandle dcHandle, FontHandle font, const std::wstring& s)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    return MeasureWidth(dc, font, s.c_str(), (int)s.size());
}

int LineHeight(DeviceContextHandle dcHandle, FontHandle font)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    UseFont uf(dc, NativeFont(font));
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    return tm.tmHeight + tm.tmExternalLeading;
}

std::wstring OneLine(const std::wstring& s)
{
    std::wstring out = s;
    for (auto& c : out)
        if (c == L'\r' || c == L'\n' || c == L'\t') c = L' ';
    return out;
}

// ============================================================
// 复合小部件
// ============================================================
int Tag(DeviceContextHandle dcHandle, int x, int y, const wchar_t* text, FontHandle font,
        Color bg, Color tx, int height)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    int w = MeasureWidth(dc, font, text) + 16;
    Rect rc = { x, y, x + w, y + height };
    FillRound(dc, rc, bg, 2);
    Rect inner = { rc.left + 8, rc.top, rc.right - 8, rc.bottom };
    Text(dc, font, tx, inner, text,
         DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
    return rc.right;
}

void PillRight(DeviceContextHandle dcHandle, int rightX, int y, const wchar_t* text, FontHandle font,
               Color bg, Color tx, int height)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    int w = MeasureWidth(dc, font, text) + 18;
    Rect rc = { rightX - w, y, rightX, y + height };
    FillRound(dc, rc, bg, height / 2);
    Rect inner = { rc.left + 9, rc.top, rc.right - 9, rc.bottom };
    Text(dc, font, tx, inner, text,
         DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
}

void StatusTag(DeviceContextHandle dcHandle, int rightX, int centerY, const wchar_t* text, FontHandle font,
               Color bg, Color border, Color tx, Color dot,
               int height)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    int tw = MeasureWidth(dc, font, text);
    int w  = tw + 34;
    Rect rc = { rightX - w, centerY - height / 2,
                rightX,     centerY + height / 2 };
    FillRound(dc, rc, bg, height / 2);
    Stroke(dc, rc, border, height / 2);
    Dot(dc, rc.left + 14, centerY, 8, dot);
    Rect inner = { rc.left + 26, rc.top, rc.right - 4, rc.bottom };
    Text(dc, font, tx, inner, text,
         DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
}

int KbdChipWidth(DeviceContextHandle dcHandle, const wchar_t* key, const wchar_t* label, FontHandle font)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    return MeasureWidth(dc, font, key) + 12 + 5 + MeasureWidth(dc, font, label);
}

void KbdChip(DeviceContextHandle dcHandle, int rightX, int centerY, const wchar_t* key,
             const wchar_t* label, FontHandle font)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    int kw = MeasureWidth(dc, font, key);
    int lw = MeasureWidth(dc, font, label);
    int chipW = kw + 12;
    int total = chipW + 5 + lw;
    int x = rightX - total;

    Rect rc = { x, centerY - 9, x + chipW, centerY + 9 };
    FillRound(dc, rc, Pal().chipBg, 4);
    Stroke(dc, rc, Pal().chipBorder, 4);
    {
        Rect rk = { rc.left + 6, rc.top, rc.left + 6 + kw, rc.bottom };
        Text(dc, font, RGB(90, 98, 112), rk, key,
             DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
    }
    {
        Rect rl = { x + chipW + 5, centerY - 10, rightX, centerY + 10 };
        Text(dc, font, Pal().textFaint, rl, label,
             DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
    }
}

void IconTile(DeviceContextHandle dcHandle, const Rect& rc, const wchar_t* glyph, FontHandle iconFont,
              Color bg, Color tx, int radius)
{
    HDC dc = reinterpret_cast<HDC>(dcHandle);
    FillRound(dc, rc, bg, radius);
    Text(dc, iconFont, tx, rc, glyph,
         DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
}

} // namespace gfx
} // namespace ui
} // namespace air
