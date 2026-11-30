#include "ConfigPage.h"
#include "NeutralWin32.h"
#include "core/App.h"
#include "core/Format.h"
#include "../ipc/Ipc.h"

using namespace air::ui;
using namespace arecord;

void ConfigPage::OnShow(bool shown)
{
    if (!shown) {
        KillTimer(TIMER_SYSINFO);
        m_darkHot.Leave();   // 离开页面时清掉开关的悬停/按下态
        m_rcDarkToggle = {};
        return;
    }
    m_sys = sysinfo::Collect();
    m_sysLoaded = true;
    StartTimer(TIMER_SYSINFO, 2000);
}

void ConfigPage::OnLayout(const air::ui::Rect& content)
{
    m_content = content;   // 输入坐标换算基准（客户区绝对几何 ↔ 内容区相对输入）
    m_viewH   = content.bottom - content.top;
    ClampScroll();
}

bool ConfigPage::OnTimer(uintptr_t id)
{
    if (id != TIMER_SYSINFO) return false;
    m_sys = sysinfo::Collect();
    m_shell->InvalidateContent();
    return true;
}

// ============================================================
// 暗色模式开关（自绘热区）
// ============================================================
bool ConfigPage::HitDarkToggle(air::ui::Point clientPt) const
{
    return m_rcDarkToggle.right > m_rcDarkToggle.left &&
           arecord::detail::Hit(m_rcDarkToggle, clientPt);
}

// 内容区相对输入坐标 → 客户区绝对坐标（热区几何是绝对坐标）
static air::ui::Point AbsPoint(const air::ui::Rect& content, air::ui::Point rel)
{
    return { rel.x + content.left, rel.y + content.top };
}

bool ConfigPage::OnMouseDown(air::ui::Point pt)
{
    const air::ui::Point abs = AbsPoint(m_content, pt);
    if (HitDarkToggle(abs)) {
        SetCapture(true);   // 拖出再松手 = 取消
        m_darkHot.Down(kHotDarkToggle);
        InvalidateRegion(m_rcDarkToggle);
        return true;
    }
    return false;
}

bool ConfigPage::OnMouseUp(air::ui::Point pt)
{
    if (!m_darkHot.Pressing()) return false;
    const air::ui::Point abs = AbsPoint(m_content, pt);
    const bool clicked = HitDarkToggle(abs) && m_darkHot.Release(kHotDarkToggle);
    SetCapture(false);
    if (clicked)
        m_app.SetThemeDark(!m_app.IsDark());
    InvalidateRegion(m_rcDarkToggle);
    return true;
}

bool ConfigPage::OnMouseMove(air::ui::Point pt)
{
    const air::ui::Point abs = AbsPoint(m_content, pt);
    const bool dirty = m_darkHot.Move(HitDarkToggle(abs) ? kHotDarkToggle : 0);
    if (dirty) InvalidateRegion(m_rcDarkToggle);
    return dirty;
}

bool ConfigPage::OnMouseLeave()
{
    const bool dirty = m_darkHot.Leave();
    if (dirty) InvalidateRegion(m_rcDarkToggle);
    return dirty;
}

bool ConfigPage::HandCursorAt(air::ui::Point pt)
{
    const air::ui::Point abs = AbsPoint(m_content, pt);
    return HitDarkToggle(abs);
}

void ConfigPage::DrawInfoCard(Canvas& g, air::ui::Rect rc, const CardData& c)
{
    const Palette& p = Pal();
    const Metrics& m = Mx();

    g.FillRound(rc, p.surface, m.radiusLg);
    g.Stroke(rc, p.split, m.radiusLg);

    // 头部：图标块 + 标题 + 右上角状态
    air::ui::Rect ic = { rc.left + 14, rc.top + 10, rc.left + 40, rc.top + 36 };
    g.IconTile(ic, c.glyph, FontRole::Icon, p.primarySoft, p.primary, 6);

    air::ui::Rect rcT = { ic.right + 8, rc.top + 10, rc.right - 90, rc.top + 36 };
    g.Text(rcT, c.title, FontRole::Title, p.text,
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    if (!c.badge.empty()) {
        g.PillRight(rc.right - 14, rc.top + 13, c.badge, FontRole::Meta,
                    c.badgeOk ? p.okSoft : p.primarySoft,
                    c.badgeOk ? p.okText : p.primaryText);
    }

    // 行
    int y = rc.top + 44;
    for (auto& row : c.rows) {
        auto f = ipc::SplitTabs(row);
        const std::wstring k = f.size() > 0 ? f[0] : L"";
        const std::wstring v = f.size() > 1 ? f[1] : L"";
        int bar = f.size() > 2 ? _wtoi(f[2].c_str()) : -1;

        air::ui::Rect rcK = { rc.left + 16, y, rc.left + 112, y + 22 };
        g.Text(rcK, k, FontRole::Meta, p.textFaint,
               DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

        bool hasBar = (bar >= 0 && bar <= 100);
        int vRight = hasBar ? rc.right - 16 - 158 : rc.right - 16;
        air::ui::Rect rcV = { rc.left + 118, y, vRight, y + 22 };
        g.Text(rcV, v, FontRole::Body, p.text,
               DT_SINGLELINE | DT_LEFT | DT_VCENTER |
               DT_END_ELLIPSIS | DT_NOPREFIX);

        if (hasBar) {
            air::ui::Rect rcBar = { rc.right - 16 - 160, y + 7, rc.right - 16 - 46,
                           y + 14 };
            g.ProgressBar(rcBar, bar, RGB(239, 241, 244),
                          p.primary, RGB(250, 173, 20), RGB(229, 72, 77));

            const std::wstring pct = fmt::Format(L"%d%%", bar);
            air::ui::Rect rcPct = { rc.right - 16 - 42, y, rc.right - 16, y + 22 };
            g.Text(rcPct, pct, FontRole::Meta, p.textFaint,
                   DT_SINGLELINE | DT_RIGHT | DT_VCENTER | DT_NOPREFIX);
        }
        y += 26;
    }
}

void ConfigPage::OnPaint(Canvas& g, const air::ui::Rect& content)
{
    if (!m_sysLoaded) {
        m_sys = sysinfo::Collect();
        m_sysLoaded = true;
    }

    int x0 = content.left;
    int x1 = content.right;
    int W  = x1 - x0;
    int colW = (W - 14) / 2;

    std::wstring dbPath = L"%APPDATA%\\AireRecord\\airecord.db";

    std::wstring svcText;
    int svcState = sysinfo::QueryServiceState(L"AireRecord", svcText);

    std::vector<CardData> cards;

    // 1) 服务与进程
    {
        CardData c = { L"\xE9F9", L"服务与进程",
                       svcState == 2 ? L"运行中"
                     : (svcState == 1 ? L"已停止" : L"未安装"),
                       svcState == 2, {} };
        c.rows.push_back(L"运行模式\t系统服务 + 会话代理\t-1");
        c.rows.push_back(fmt::Format(L"服务状态\t● %s\t-1", svcText.c_str()));
        c.rows.push_back(L"启动类型\t自动（随系统启动）\t-1");
        c.rows.push_back(std::wstring(L"IPC 管道\t") + ipc::PipeName() + L"\t-1");
        c.rows.push_back(L"数据库\t" + dbPath + L"\t-1");
        cards.push_back(std::move(c));
    }

    // 2) 操作系统
    {
        CardData c = { L"\xE770", L"操作系统", L"已采集", true, {} };
        c.rows.push_back(L"系统版本\t" + m_sys.osName + L"（Build " +
                         m_sys.osBuild + L"）\t-1");
        c.rows.push_back(L"系统架构\t" + m_sys.arch + L" · 中文简体\t-1");
        c.rows.push_back(L"计算机名\t" + m_sys.computerName + L"\t-1");
        c.rows.push_back(L"当前用户\t" + m_sys.userName + L"\t-1");
        c.rows.push_back(L"开机时长\t" + m_sys.uptime + L"\t-1");
        cards.push_back(std::move(c));
    }

    // 3) 处理器与内存
    {
        CardData c = { L"\xE950", L"处理器与内存", L"已采集", true, {} };
        c.rows.push_back(L"处理器\t" + m_sys.cpuName + L"\t-1");
        c.rows.push_back(L"逻辑处理器\t" +
                         std::to_wstring(m_sys.logicalCpu) + L" 个\t-1");
        int cpu = (int)(m_sys.cpuUsage < 0 ? 0 : m_sys.cpuUsage);
        c.rows.push_back(L"CPU 占用\t" + std::to_wstring(cpu) + L"%" +
                         L"\t" + std::to_wstring(cpu));
        double usedMB = (double)(m_sys.memTotalMB - m_sys.memAvailMB);
        int memPct = m_sys.memTotalMB
            ? (int)(usedMB * 100 / m_sys.memTotalMB) : 0;
        c.rows.push_back(L"物理内存\t" + fmt::SizeMB(m_sys.memTotalMB) + L"\t-1");
        c.rows.push_back(L"内存占用\t已用 " + fmt::SizeMB((long long)usedMB) +
                         L"\t" + std::to_wstring(memPct));
        cards.push_back(std::move(c));
    }

    // 4) 显示与外观（暗色模式开关；绘制在卡片行区之后的固定位置）
    {
        CardData c = { L"\xE793", L"显示与外观", L"已应用", true, {} };
        c.rows.push_back(std::wstring(L"主题\t") +
                         (m_app.IsDark() ? L"暗色" : L"浅色") + L"\t-1");
        c.rows.push_back(L"配色\tAnt Design 5 · 企业蓝\t-1");
        cards.push_back(std::move(c));
    }

    // 5) 显示与图形
    {
        CardData c = { L"\xE7F4", L"显示与图形", L"已采集", true, {} };
        c.rows.push_back(L"显卡\t" + m_sys.gpuName + L"\t-1");
        c.rows.push_back(L"主显示器\t" + m_sys.primaryRes + L"\t-1");
        c.rows.push_back(L"显示器数量\t" +
                         std::to_wstring(m_sys.monitorCount) + L" 台\t-1");
        cards.push_back(std::move(c));
    }

    // 5) 磁盘
    {
        CardData c = { L"\xEDA2", L"磁盘", L"已采集", true, {} };
        for (auto& d : m_sys.disks) {
            int pct = d.totalMB
                ? (int)(((d.totalMB - d.freeMB) * 100) / d.totalMB) : 0;
            c.rows.push_back(d.letter + L" 剩余\t" + fmt::SizeMB(d.freeMB) +
                             L" / " + fmt::SizeMB(d.totalMB) + L"\t" +
                             std::to_wstring(pct));
        }
        if (m_sys.disks.empty())
            c.rows.push_back(L"磁盘\t未采集到固定磁盘\t-1");
        cards.push_back(std::move(c));
    }

    // 6) 网络
    {
        CardData c = { L"\xE968", L"网络",
                       m_sys.netIp.empty() ? L"未连接" : L"已连接",
                       !m_sys.netIp.empty(), {} };
        c.rows.push_back(L"主机名\t" + m_sys.computerName + L"\t-1");
        c.rows.push_back(L"IP 地址\t" +
                         (m_sys.netIp.empty() ? L"—" : m_sys.netIp) + L"\t-1");
        c.rows.push_back(L"网卡\t" +
                         (m_sys.netAdapter.empty() ? L"—" : m_sys.netAdapter) +
                         L"\t-1");
        cards.push_back(std::move(c));
    }

    // 7) 快捷键
    {
        CardData c = { L"\xE765", L"快捷键", L"3 个已启用", false, {} };
        c.rows.push_back(L"呼出主窗口\tCtrl + Shift + V\t-1");
        c.rows.push_back(L"搜索\tF3\t-1");
        c.rows.push_back(L"手动录入\tF4\t-1");
        cards.push_back(std::move(c));
    }

    // 8) 功能模块
    {
        CardData c = { L"\xE71A", L"功能模块（插件注册）",
                       L"1 / 3 已启用", false, {} };
        c.rows.push_back(L"剪贴板\t运行中 · ClipboardPlugin\t-1");
        c.rows.push_back(L"文件监控\t规划中 · FileWatchPlugin\t-1");
        c.rows.push_back(L"打印监控\t规划中 · PrintWatchPlugin\t-1");
        cards.push_back(std::move(c));
    }

    // 双栏瀑布流：每张卡放进当前较矮的一列。交替分栏在卡片行数不均时
    // 会把一列堆到视口之外（旧的固定交替把「网络」「功能模块」挤掉了）。
    const int kGap = 14;

    struct PlacedCard { air::ui::Rect rc; const CardData* card; };
    std::vector<PlacedCard> placed;
    placed.reserve(cards.size());

    int yL = 0, yR = 0;   // 相对布局原点（0 = 内容区顶部 + 2px）
    for (auto& c : cards) {
        const int h = CardHeight((int)c.rows.size());
        air::ui::Rect rc;
        if (yL <= yR) {
            rc = { x0, yL, x0 + colW, yL + h };
            yL += h + kGap;
        } else {
            rc = { x0 + colW + kGap, yR, x1, yR + h };
            yR += h + kGap;
        }
        placed.push_back({ rc, &c });
    }

    const int colH = (yL > yR ? yL : yR);
    m_contentH = colH > 0 ? colH - kGap : 0;
    m_viewH    = content.bottom - content.top;
    ClampScroll();

    const int top = content.top + 2 - m_scroll;

    m_rcThemeCard = {};
    g.PushClip(content);
    for (auto& slot : placed) {
        air::ui::Rect rc = slot.rc;
        rc.top    = top + slot.rc.top;
        rc.bottom = top + slot.rc.bottom;
        if (wcscmp(slot.card->title, L"显示与外观") == 0) m_rcThemeCard = rc;
        DrawInfoCard(g, rc, *slot.card);
    }

    // 暗色开关：盖在「显示与外观」卡第一行（主题行）的取值区右侧
    if (m_rcThemeCard.right > m_rcThemeCard.left)
        DrawDarkToggle(g, content);
    g.PopClip();

    DrawScrollBar(g, content);
}

void ConfigPage::DrawDarkToggle(Canvas& g, const air::ui::Rect& content)
{
    // 「显示与外观」卡完全滚出视口时不参与命中，避免点击落在空处。
    if (m_rcThemeCard.bottom <= content.top ||
        m_rcThemeCard.top >= content.bottom) {
        m_rcDarkToggle = {};
        return;
    }

    const Palette& p = Pal();
    const bool dark = m_app.IsDark();

    // 开关轨道 40x22，圆心在第一行垂直中线
    const int trackW = 40, trackH = 22;
    const int cx = m_rcThemeCard.right - 16 - trackW;
    const int cy = m_rcThemeCard.top + 44 + (26 - trackH) / 2;   // 第一行区
    m_rcDarkToggle = { cx - 4, cy - 3, cx + trackW + 4, cy + trackH + 3 };

    const bool hov   = m_darkHot.Hovered(kHotDarkToggle);
    const bool press = m_darkHot.Pressed(kHotDarkToggle);

    air::ui::Rect track = { cx, cy, cx + trackW, cy + trackH };
    g.FillRound(track, dark ? p.primary : p.chipBg, trackH / 2);
    if (hov || press)
        g.Stroke(track, press ? p.primaryDown : p.primary, trackH / 2);

    // 滑块：暗色在右、浅色在左
    const int knobD = trackH - 6;
    int kx = dark ? cx + trackW - knobD - 3 : cx + 3;
    air::ui::Rect knob = { kx, cy + 3, kx + knobD, cy + 3 + knobD };
    g.FillRound(knob, dark ? p.primaryText : RGB(255, 255, 255), knobD / 2);
    // 微阴影感：滑块下缘一层深描边（浅色模式）
    if (!dark)
        g.Stroke(knob, p.chipBorder, knobD / 2);
}

// ============================================================
// 纵向滚动（卡片区高于视口时由滚轮驱动）
// ============================================================
bool ConfigPage::OnMouseWheel(int delta, air::ui::Point pt)
{
    (void)pt;   // 整页只有一个滚动体，滚轮落在哪一列都滚同一段
    const int maxScroll = (m_contentH > m_viewH) ? (m_contentH - m_viewH) : 0;
    if (maxScroll <= 0 || delta == 0) return false;

    // 一格滚轮（120）约两行半卡片行；触控板的小 delta 按比例走。
    int next = m_scroll - (delta * 60) / 120;
    if (next < 0) next = 0;
    if (next > maxScroll) next = maxScroll;
    if (next == m_scroll) return false;
    m_scroll = next;
    return true;
}

void ConfigPage::ClampScroll()
{
    const int maxScroll = (m_contentH > m_viewH) ? (m_contentH - m_viewH) : 0;
    if (m_scroll < 0) m_scroll = 0;
    if (m_scroll > maxScroll) m_scroll = maxScroll;
}

void ConfigPage::DrawScrollBar(Canvas& g, const air::ui::Rect& content)
{
    if (m_contentH <= m_viewH || m_viewH <= 0) return;

    // 画在内容区右侧的外边距里：不压卡片，也不吃内容宽度。
    const int trackX   = content.right + 4;
    const int trackTop = content.top;
    const int trackH   = m_viewH;
    int thumbH = trackH * m_viewH / m_contentH;
    if (thumbH < 24) thumbH = 24;
    if (thumbH > trackH) thumbH = trackH;

    const int maxScroll = m_contentH - m_viewH;
    const int travel = trackH - thumbH;
    const int thumbTop = trackTop + travel * m_scroll / maxScroll;

    air::ui::Rect thumb = { trackX, thumbTop, trackX + 4, thumbTop + thumbH };
    g.FillRound(thumb, Pal().chipBorder, 2);
}
