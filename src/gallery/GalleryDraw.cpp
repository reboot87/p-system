// ============================================================
// AirUI — GalleryDraw.cpp
// 组件画廊的共享绘制代码，供无头截图和 GUI 预览程序复用。
// ============================================================
#include "GalleryDraw.h"
#include "AirUi.h"
#include "internal/Components.h"

#include <cstdio>
#include <iomanip>
#include <sstream>
#include <string>

namespace air {
namespace ui {
namespace gallery {

static std::wstring ColorToHex(Color c)
{
    std::wostringstream ss;
    ss << L'#' << std::hex << std::uppercase << std::setfill(L'0')
       << std::setw(2) << GetRValue(c)
       << std::setw(2) << GetGValue(c)
       << std::setw(2) << GetBValue(c);
    return ss.str();
}

static void Section(Canvas& g, int x, int y, int right,
                    const wchar_t* title, const wchar_t* desc)
{
    const Palette& p = Pal();
    g.Text({x, y, right, y + 28}, title, FontRole::Section, p.text,
           dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    if (desc && *desc) {
        int titleW = g.MeasureWidth(title, FontRole::Section);
        int dx = x + (titleW + 24 > 220 ? titleW + 24 : 220);
        g.Text({dx, y, right, y + 28}, desc, FontRole::Meta, p.textFaint,
               dt::SingleLine | dt::Left | dt::VCenter | dt::EndEllipsis |
               dt::NoPrefix);
    }
    g.HLine(x, right, y + 32, p.split);
}

static Color ContrastText(Color c)
{
    int lum = (GetRValue(c) * 299 + GetGValue(c) * 587 + GetBValue(c) * 114) / 1000;
    return lum > 140 ? RGB(31, 35, 41) : RGB(255, 255, 255);
}

static void Swatch(Canvas& g, const Rect& rc, Color color,
                   const std::wstring& name)
{
    const Palette& p = Pal();
    Color tx = ContrastText(color);
    g.FillRound(rc, color, Mx().radiusMd);
    g.Stroke(rc, p.border, Mx().radiusMd);
    g.Text({rc.left + 8, rc.top + 6, rc.right - 8, rc.top + 24},
           name, FontRole::Meta, tx,
           dt::SingleLine | dt::Left | dt::VCenter | dt::EndEllipsis |
           dt::NoPrefix);
    g.Text({rc.left + 8, rc.bottom - 26, rc.right - 8, rc.bottom - 6},
           ColorToHex(color), FontRole::Meta, tx,
           dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
}

static void ButtonMatrix(Canvas& g, int x, int y)
{
    const Palette& p = Pal();
    const wchar_t* colNames[] = { L"Primary", L"Secondary", L"Danger", L"Ghost" };
    const wchar_t* colText[] = { L"主按钮", L"次按钮", L"危险操作", L"幽灵按钮" };
    BtnStyle styles[] = { BtnStyle::Primary, BtnStyle::Secondary,
                          BtnStyle::Danger, BtnStyle::Ghost };
    const wchar_t* rowNames[] = { L"Normal", L"Hover", L"Pressed", L"Disabled" };

    int labelW = 88;
    int bw = 150;
    int bh = 36;
    int gapX = 18;
    int rowH = 46;

    for (int c = 0; c < 4; ++c) {
        int cx = x + labelW + c * (bw + gapX);
        g.Text({cx, y - 22, cx + bw, y},
               colNames[c], FontRole::Meta, p.textFaint,
               dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    }

    for (int r = 0; r < 4; ++r) {
        int ry = y + r * rowH;
        g.Text({x, ry, x + labelW - 12, ry + bh},
               rowNames[r], FontRole::Meta, p.textSub,
               dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
        for (int c = 0; c < 4; ++c) {
            int cx = x + labelW + c * (bw + gapX);
            Rect rc = { cx, ry, cx + bw, ry + bh };
            g.Button(rc, colText[c], styles[c],
                     r == 1, r == 2, r == 3);
        }
    }
}

static void PrimitiveSection(Canvas& g, int x, int y, int right)
{
    (void)right;
    const Palette& p = Pal();
    const Metrics& m = Mx();

    // 标签
    g.Text({x, y, x + 88, y + 24}, L"Tag", FontRole::Meta, p.textFaint,
           dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    int tx = x + 96;
    tx = g.Tag(tx, y + 1, L"剪贴板", FontRole::Meta,
               p.primarySoft, p.primaryText, m.tagH) + 8;
    tx = g.Tag(tx, y + 1, L"已完成", FontRole::Meta,
               p.okSoft, p.okText, m.tagH) + 8;
    tx = g.Tag(tx, y + 1, L"待处理", FontRole::Meta,
               p.warnSoft, p.warnText, m.tagH) + 8;
    tx = g.Tag(tx, y + 1, L"失败", FontRole::Meta,
               p.errorSoft, p.errorText, m.tagH) + 8;
    g.Tag(tx, y + 1, L"备注", FontRole::Meta,
          p.noteBg, p.textSub, m.tagH);

    // 胶囊 / 状态胶囊
    int y2 = y + 46;
    g.Text({x, y2 - 12, x + 88, y2 + 12}, L"Pill", FontRole::Meta, p.textFaint,
           dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    g.PillRight(x + 420, y2, L"运行中", FontRole::Meta,
                p.okSoft, p.okText, m.tagH);
    g.PillRight(x + 570, y2, L"规划中", FontRole::Meta,
                p.sunken, p.textSub, m.tagH);

    g.Text({x, y2 + 34, x + 88, y2 + 58}, L"Status", FontRole::Meta, p.textFaint,
           dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    g.StatusTag(x + 420, y2 + 46, L"服务正常", FontRole::Meta,
                p.okSoft, p.okBorder, p.okText, p.ok, m.statusTagH);
    g.StatusTag(x + 570, y2 + 46, L"服务异常", FontRole::Meta,
                p.errorSoft, p.errorBorder, p.errorText, p.error,
                m.statusTagH);

    // 键位提示
    int y3 = y + 112;
    g.Text({x, y3 - 12, x + 88, y3 + 12}, L"Kbd", FontRole::Meta, p.textFaint,
           dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    g.KbdChip(x + 570, y3, L"Ctrl", L"搜索");
    g.KbdChip(x + 420, y3, L"Enter", L"确认");

    // 图标块
    int y4 = y + 160;
    g.Text({x, y4 - 12, x + 88, y4 + 12}, L"IconTile", FontRole::Meta,
           p.textFaint,
           dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    const wchar_t* glyphs[] = { L"\xE8C8", L"\xE8B7", L"\xE749", L"\xE70F", L"\xE713" };
    Color iconBg[] = { p.primarySoft, RGB(230,244,241), RGB(243,238,255),
                          p.okSoft, p.warnSoft };
    Color iconTx[] = { p.primary, RGB(15,163,127), RGB(123,97,255),
                          p.okText, p.warnText };
    for (int i = 0; i < 5; ++i) {
        Rect rc = { x + 96 + i * 56, y4 - 8, x + 136 + i * 56, y4 + 32 };
        g.IconTile(rc, glyphs[i], FontRole::IconLarge,
                   iconBg[i], iconTx[i], m.radiusMd);
    }

    // 进度条
    int y5 = y + 220;
    g.Text({x, y5 - 12, x + 88, y5 + 12}, L"Progress", FontRole::Meta,
           p.textFaint,
           dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    int pcts[] = { 24, 64, 92 };
    Color cols[] = { p.primary, p.warn, p.error };
    for (int i = 0; i < 3; ++i) {
        int px = x + 96 + i * 176;
        Rect rc = { px, y5 - 4, px + 150, y5 + 4 };
        g.ProgressBar(rc, pcts[i], p.sunken, cols[i], p.warn, p.error);
        g.Text({px, y5 - 30, px + 150, y5 - 10},
               std::to_wstring(pcts[i]) + L"%", FontRole::Meta,
               p.textSub,
               dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    }
}

static void TypographyPanel(Canvas& g, const Rect& rc)
{
    const Palette& p = Pal();
    g.FillRound(rc, p.surface, Mx().radiusLg);
    g.Stroke(rc, p.split, Mx().radiusLg);

    int x = rc.left + 16;
    int right = rc.right - 16;
    int y = rc.top + 14;

    g.Text({x, y, right, y + 24}, L"Typography", FontRole::Section, p.text,
           dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    y += 34;

    g.Text({x, y, right, y + 30}, L"1,286", FontRole::Display, p.text,
           dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    g.Text({x + 88, y + 14, right, y + 30}, L"条记录 · Display / 22", FontRole::Meta,
           p.textFaint, dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    y += 40;

    g.Text({x, y, right, y + 24}, L"区块标题 Section / 14 semibold",
           FontRole::Section, p.text,
           dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    y += 28;

    g.Text({x, y, right, y + 22}, L"小标题 Title / 13 semibold",
           FontRole::Title, p.text,
           dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    y += 26;

    g.Text({x, y, right, y + 22},
           L"正文 Body：自动记录剪贴板内容，支持搜索与备注。",
           FontRole::Body, p.text,
           dt::SingleLine | dt::Left | dt::VCenter | dt::EndEllipsis |
           dt::NoPrefix);
    y += 26;

    g.Text({x, y, right, y + 20},
           L"元信息 Meta：2026-11-03 20:30 · 来源 剪贴板",
           FontRole::Meta, p.textFaint,
           dt::SingleLine | dt::Left | dt::VCenter | dt::EndEllipsis |
           dt::NoPrefix);

    // 模拟列表行
    y += 34;
    Rect row = { x, y, right, y + 56 };
    g.FillRound(row, p.hover, Mx().radiusMd);
    Rect ic = { row.left + 12, row.top + 12, row.left + 44, row.top + 44 };
    g.IconTile(ic, L"\xE8C8", FontRole::Icon, p.iconTile, p.primary, 6);
    g.TextRow({row.left + 56, row.top, row.right - 160, row.bottom},
              L"复制的一段示例文本，用于展示列表条目的排版层级",
              FontRole::Body, p.text);
    g.Tag(row.right - 140, row.top + 18, L"剪贴板", FontRole::Meta,
          p.primarySoft, p.primaryText, Mx().tagH);
}

static void EmptyPanel(Canvas& g, const Rect& rc)
{
    const Palette& p = Pal();
    g.FillRound(rc, p.surface, Mx().radiusLg);
    g.Stroke(rc, p.split, Mx().radiusLg);

    EmptyState st;
    st.title = L"暂无数据";
    st.steps = L"复制任意文字后，记录会自动出现在这里\n也可以点击右上角「手动录入」添加一条";
    st.foot  = L"支持搜索、备注与批量清理";
    g.EmptyState(rc, st);
}

void DrawGallery(Canvas& g, int left, int top, int width, bool dark)
{
    const Palette& p = Pal();
    const Metrics& m = Mx();
    int right = left + width;
    int y0 = top;

    // ---- 页头 ----
    g.Text({left, y0 + 22, right, y0 + 58}, L"AirUI 组件渲染预览",
           FontRole::Display, p.text,
           dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    g.Text({left, y0 + 58, right, y0 + 82},
           L"企业级 Win32 自绘组件库 · Theme / Canvas / Gfx / Components",
           FontRole::Meta, p.textSub,
           dt::SingleLine | dt::Left | dt::VCenter | dt::NoPrefix);
    g.StatusTag(right, y0 + 52, dark ? L"Dark · 96 DPI" : L"Light · 96 DPI",
                FontRole::Meta,
                p.okSoft, p.okBorder, p.okText, p.ok, m.statusTagH);
    g.HLine(left, right, y0 + 94, p.split);

    // ---- 1. 调色板 ----
    Section(g, left, y0 + 110, right, L"调色板 / Palette",
            L"语义化设计令牌，换肤只改这一层");

    struct SwatchDef { const wchar_t* name; Color color; };
    SwatchDef sw1[] = {
        { L"bg",          p.bg },
        { L"surface",     p.surface },
        { L"sunken",      p.sunken },
        { L"border",      p.border },
        { L"primary",     p.primary },
        { L"primarySoft", p.primarySoft },
        { L"okSoft",      p.okSoft },
        { L"warnSoft",    p.warnSoft },
        { L"errorSoft",   p.errorSoft },
    };
    SwatchDef sw2[] = {
        { L"text",         p.text },
        { L"textSub",      p.textSub },
        { L"textFaint",    p.textFaint },
        { L"textDisabled", p.textDisabled },
        { L"selectFill",   p.selectFill },
        { L"selectRing",   p.selectRing },
        { L"noteBg",       p.noteBg },
        { L"iconTile",     p.iconTile },
        { L"chipBg",       p.chipBg },
    };

    int gap = 12;
    int sw = (width - 8 * gap) / 9;
    if (sw < 48) sw = 48;
    int sh = 52;
    for (int i = 0; i < 9; ++i) {
        int sx = left + i * (sw + gap);
        Swatch(g, {sx, y0 + 154, sx + sw, y0 + 154 + sh},
               sw1[i].color, sw1[i].name);
        Swatch(g, {sx, y0 + 216, sx + sw, y0 + 216 + sh},
               sw2[i].color, sw2[i].name);
    }

    // ---- 2. 按钮 ----
    Section(g, left, y0 + 300, right, L"按钮 / Buttons",
            L"Primary · Secondary · Danger · Ghost —— 含 hover / pressed / disabled");
    ButtonMatrix(g, left, y0 + 352);

    // ---- 3. 基础组件 ----
    Section(g, left, y0 + 534, right, L"基础组件 / Primitives",
            L"Tag · Pill · StatusTag · KbdChip · IconTile · ProgressBar");
    PrimitiveSection(g, left, y0 + 572, right);

    // ---- 4. 卡片 ----
    Section(g, left, y0 + 830, right, L"卡片 / Card",
            L"图标 + 标题 + 描述 + 大数字 + 状态胶囊 + 底部入口");

    int cardW = (width - 32) / 3;
    int cardH = 188;
    int cardY = y0 + 874;
    auto makeCard = [&](int idx, const wchar_t* glyph, Color icBg,
                        Color icTx, const wchar_t* title,
                        const wchar_t* desc, const wchar_t* number,
                        const wchar_t* unit, const wchar_t* badgeText,
                        bool badgeOk, bool disabled) {
        Card::Config cfg;
        cfg.rect = { left + idx * (cardW + 16), cardY,
                     left + idx * (cardW + 16) + cardW, cardY + cardH };
        cfg.icon.glyph = glyph;
        cfg.icon.bg = icBg;
        cfg.icon.color = icTx;
        cfg.icon.size = 40;
        cfg.icon.radius = 10;
        cfg.title = title;
        cfg.desc = desc;
        cfg.number = number;
        cfg.unit = unit;
        cfg.badge.text = badgeText;
        cfg.badge.ok = badgeOk;
        cfg.linkText = disabled ? L"敬请期待" : L"进入模块 →";
        cfg.disabled = disabled;
        Card card(cfg);
        card.Paint(g);
    };

    makeCard(0, L"\xE8C8", p.primarySoft, p.primary,
             L"剪贴板监控", L"自动记录剪贴板内容，支持搜索与备注",
             L"1,286", L"条记录", L"运行中", true, false);
    makeCard(1, L"\xE8B7", RGB(230,244,241), RGB(15,163,127),
             L"文件监控", L"监控指定目录的新增 / 修改 / 删除",
             L"—", L"未启用", L"规划中", false, true);
    makeCard(2, L"\xE749", RGB(243,238,255), RGB(123,97,255),
             L"打印监控", L"记录本机打印任务与文档信息",
             L"—", L"未启用", L"规划中", false, true);

    // ---- 5. 空状态 + 排版 ----
    Section(g, left, y0 + 1102, right, L"空状态与排版 / Empty & Typography",
            L"EmptyState · 字体层级 · 列表行组合");
    int panelGap = 24;
    int emptyW = (width - panelGap) * 48 / 100;
    EmptyPanel(g, {left, y0 + 1146, left + emptyW, y0 + 1438});
    TypographyPanel(g, {left + emptyW + panelGap, y0 + 1146, right, y0 + 1438});
}

std::vector<ComponentLayout> CalculateGalleryLayout(int left, int top, int width)
{
    std::vector<ComponentLayout> layouts;
    const Palette& p = Pal();
    const Metrics& m = Mx();

    // --- 1. 页头和固定元素布局 (不作为可交互组件，直接计算区域) ---
    int right = left + width;
    
    // 页头区域
    ComponentLayout header0;
    header0.cardConfig = {};
    header0.drawRect = {left, top + 22, right, top + 58};
    header0.type = ComponentLayout::Type::Card;
    layouts.push_back(header0);

    header0.cardConfig = {};
    header0.drawRect = {left, top + 58, right, top + 82};
    header0.type = ComponentLayout::Type::Card;
    layouts.push_back(header0);

    // --- 2. 调色板布局 ---
    ComponentLayout paletteSection;
    paletteSection.cardConfig = {};
    paletteSection.drawRect = {left, top + 110, right, top + 132};
    paletteSection.type = ComponentLayout::Type::Card;
    layouts.push_back(paletteSection);

    // --- 3. 按钮布局 ---
    ComponentLayout buttonSection;
    buttonSection.cardConfig = {};
    buttonSection.drawRect = {left, top + 300, right, top + 322};
    buttonSection.type = ComponentLayout::Type::Card;
    layouts.push_back(buttonSection);

    // --- 4. 卡片布局 ---
    int cardW = (width - 32) / 3;
    int cardH = 188;
    int cardY = top + 874;
    
    // 创建卡片组件配置
    auto makeCardConfig = [&](int idx, const wchar_t* glyph, Color icBg,
                            Color icTx, const wchar_t* title,
                            const wchar_t* desc, const wchar_t* number,
                            const wchar_t* unit, const wchar_t* badgeText,
                            bool badgeOk, bool disabled) {
        ComponentLayout layout;
        Card::Config cfg;
        cfg.rect = { left + idx * (cardW + 16), cardY,
                     left + idx * (cardW + 16) + cardW, cardY + cardH };
        cfg.icon.glyph = glyph;
        cfg.icon.bg = icBg;
        cfg.icon.color = icTx;
        cfg.icon.size = 40;
        cfg.icon.radius = 10;
        cfg.title = title;
        cfg.desc = desc;
        cfg.number = number;
        cfg.unit = unit;
        cfg.badge.text = badgeText;
        cfg.badge.ok = badgeOk;
        cfg.linkText = disabled ? L"敬请期待" : L"进入模块 →";
        cfg.disabled = disabled;
        
        layout.cardConfig = cfg;
        layout.drawRect = cfg.rect;
        layout.type = ComponentLayout::Type::Card;
        layouts.push_back(layout);
    };
    
    makeCardConfig(0, L"\xE8C8", p.primarySoft, p.primary,
             L"剪贴板监控", L"自动记录剪贴板内容，支持搜索与备注",
             L"1,286", L"条记录", L"运行中", true, false);
    makeCardConfig(1, L"\xE8B7", RGB(230,244,241), RGB(15,163,127),
             L"文件监控", L"监控指定目录的新增 / 修改 / 删除",
             L"—", L"未启用", L"规划中", false, true);
    makeCardConfig(2, L"\xE749", RGB(243,238,255), RGB(123,97,255),
             L"打印监控", L"记录本机打印任务与文档信息",
             L"—", L"未启用", L"规划中", false, true);

    return layouts;
}

} // namespace gallery
} // namespace ui
} // namespace air
