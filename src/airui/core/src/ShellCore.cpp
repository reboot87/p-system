// ============================================================
// AirUI - ShellCore.cpp
// Platform-free shell state for Caption / NavBar / StatusBar.
// ============================================================
#include "airui/ShellCore.h"

namespace air {
namespace ui {

namespace {

// 把分组压成布局输入：只要「有没有标题」和条目 id，业务字段
// （图标 / 角标 / 禁用态）不参与几何，避免复制整份导航。
std::vector<NavLayoutGroup> ToLayoutGroups(const std::vector<ShellNavGroup>& groups)
{
    std::vector<NavLayoutGroup> out;
    out.reserve(groups.size());
    for (const auto& g : groups)
    {
        NavLayoutGroup lg;
        lg.hasTitle = !g.title.empty();
        lg.itemIds.reserve(g.items.size());
        for (const auto& it : g.items) lg.itemIds.push_back(it.id);
        out.push_back(std::move(lg));
    }
    return out;
}

} // namespace

NavLayoutStyle CompactNavStyle()
{
    NavLayoutStyle s;
    s.topPad       = 10;
    s.leftPad      = 8;
    s.rightPad     = 8;
    s.titleLeft    = 14;
    s.titleRight   = 8;
    s.titleH       = 24;
    s.titleAdvance = 24;
    s.itemGap      = 0;
    s.groupGap     = 6;
    s.bottomPad    = 0;
    return s;
}

NavLayoutStyle RoomyNavStyle(const Metrics& mx)
{
    NavLayoutStyle s;
    s.topPad       = mx.unit * 2;
    s.leftPad      = mx.unit * 2;
    s.rightPad     = mx.unit;
    s.titleLeft    = mx.unit;
    s.titleRight   = mx.unit;
    s.titleH       = 18;
    s.titleAdvance = 18 + mx.unit;
    s.itemGap      = mx.unit;
    s.groupGap     = mx.unit * 2;
    s.bottomPad    = mx.unit * 2;
    return s;
}

NavLayout ComputeNavLayout(const Rect& navRect,
                           const std::vector<NavLayoutGroup>& groups,
                           const Metrics& mx,
                           const NavLayoutStyle& style,
                           int scroll)
{
    NavLayout out;
    if (navRect.Empty()) return out;

    const int itemH = mx.rowH > 0 ? mx.rowH : 1;
    int y = navRect.top + style.topPad;   // 绝对 y，滚动只影响绘制 / 命中矩形
    for (const auto& g : groups)
    {
        if (g.hasTitle)
        {
            out.titleRects.push_back(Rect{ navRect.left + style.titleLeft,
                                           y - scroll,
                                           navRect.right - style.titleRight,
                                           y - scroll + style.titleH });
            y += style.titleAdvance;
        }
        else
        {
            out.titleRects.push_back(Rect{});
        }
        for (int id : g.itemIds)
        {
            out.itemRects.push_back(Rect{ navRect.left + style.leftPad,
                                          y - scroll,
                                          navRect.right - style.rightPad,
                                          y - scroll + itemH });
            out.itemIds.push_back(id);
            y += itemH + style.itemGap;
        }
        y += style.groupGap;
    }
    out.contentH = (y - navRect.top) + style.bottomPad;
    return out;
}

void ShellCore::SetNavGroups(std::vector<ShellNavGroup> groups)
{
    m_groups = std::move(groups);
    m_layoutGroups = ToLayoutGroups(m_groups);
    m_navItemRects.clear();
    m_navItemIds.clear();
    m_navTitleRects.clear();
}

void ShellCore::SetActiveNav(int id)
{
    m_activeNav = id;
}

void ShellCore::SetNavBadge(int id, const std::wstring& text, bool ok)
{
    for (auto& g : m_groups)
    {
        for (auto& it : g.items)
        {
            if (it.id == id)
            {
                it.badge = text;
                it.badgeOk = ok;
                return;
            }
        }
    }
}

void ShellCore::SetShellGeometry(int captionH, int statusH, int navW,
                                 int captionActionW)
{
    // 0 is meaningful: the backend may have no status bar / sidebar.
    m_captionH = captionH > 0 ? captionH : 0;
    m_statusH  = statusH  > 0 ? statusH  : 0;
    m_navW     = navW     > 0 ? navW     : 0;
    m_captionActionW = captionActionW > 0 ? captionActionW : 0;
}

void ShellCore::Layout(const Rect& client)
{
    m_captionRect = { client.left, client.top, client.right, client.top + m_captionH };
    m_navRect     = { client.left, m_captionRect.bottom, client.left + m_navW, client.bottom - m_statusH };
    m_statusRect  = { client.left, client.bottom - m_statusH, client.right, client.bottom };
    m_contentRect = { m_navRect.right, m_captionRect.bottom, client.right, client.bottom - m_statusH };

    LayoutNav(Mx());
}

void ShellCore::LayoutNav(const Metrics& mx)
{
    m_navItemRects.clear();
    m_navItemIds.clear();
    m_navTitleRects.clear();
    m_navContentH = 0;
    if (m_navRect.Empty()) return;

    // 先按未滚动的位置量内容高度：滚动只平移矩形，不改变总高。
    const NavLayoutStyle style = RoomyNavStyle(mx);
    NavLayout lay = ComputeNavLayout(m_navRect, m_layoutGroups, mx, style, 0);
    m_navContentH = lay.contentH;

    // 可视高度 = 导航区高度，超出部分通过滚动查看
    const int viewH = (m_navRect.bottom - m_navRect.top);
    m_navScrollMax = m_navContentH - viewH;
    if (m_navScrollMax < 0) m_navScrollMax = 0;
    if (m_navScroll > m_navScrollMax) m_navScroll = m_navScrollMax;
    if (m_navScroll < 0) m_navScroll = 0;

    if (m_navScroll > 0)
        lay = ComputeNavLayout(m_navRect, m_layoutGroups, mx, style, m_navScroll);

    m_navItemRects  = std::move(lay.itemRects);
    m_navItemIds    = std::move(lay.itemIds);
    m_navTitleRects = std::move(lay.titleRects);
}

void ShellCore::ScrollNav(int delta)
{
    if (m_navScrollMax <= 0) return;
    m_navScroll += delta;
    if (m_navScroll < 0) m_navScroll = 0;
    if (m_navScroll > m_navScrollMax) m_navScroll = m_navScrollMax;
    LayoutNav(Mx());                        // 重新生成命中矩形
}

int ShellCore::HitTestNav(const Point& p) const
{
    if (!m_navRect.Contains(p)) return -1;  // 裁剪：滚出导航区的项不可命中
    for (size_t i = 0; i < m_navItemRects.size(); ++i)
        if (m_navItemRects[i].Contains(p)) return m_navItemIds[i];
    return -1;
}

namespace {
// Rect-intersection helper (core Rect has Contains but no overlap test).
inline bool Overlaps(const Rect& a, const Rect& b)
{
    return a.left < b.right && b.left < a.right &&
           a.top < b.bottom && b.top < a.bottom;
}
} // namespace

void ShellCore::Paint(IPainter& painter, const Palette& pal, const Metrics& mx,
                      const Rect* clip)
{
    if (!clip || Overlaps(*clip, m_captionRect)) PaintCaption(painter, pal, mx);
    if (!clip || Overlaps(*clip, m_navRect))     PaintNav(painter, pal, mx, clip);
    if (!clip || Overlaps(*clip, m_statusRect))  PaintStatus(painter, pal, mx);
}

void ShellCore::PaintCaption(IPainter& painter, const Palette& pal, const Metrics& mx)
{
    if (m_captionRect.Empty()) return;
    painter.FillRect(m_captionRect, pal.surface);
    painter.StrokeRect(m_captionRect, pal.border, 1);

    const int pad = mx.unit * 2;
    Rect titleRc = m_captionRect;
    titleRc.left += pad;
    painter.Text(titleRc,(m_caption.title).c_str(), (m_caption.title).size(),FontRole::Title,pal.text,0);

    if (!m_caption.subtitle.empty())
    {
        Rect subRc = m_captionRect;
        subRc.left += pad;
        subRc.top  += 18;
        painter.Text(subRc,(m_caption.subtitle).c_str(), (m_caption.subtitle).size(),FontRole::Meta,pal.textSub,0);
    }

    if (!m_caption.badge.empty())
    {
        Rect badgeRc = m_captionRect;
        badgeRc.right -= pad + m_captionActionW;
        badgeRc.left  = badgeRc.right - 120;
        if (badgeRc.left < m_captionRect.left + pad) return;
        painter.Text(badgeRc,(m_caption.badge).c_str(), (m_caption.badge).size(),FontRole::Meta,m_caption.badgeOk ? pal.ok : pal.error,0);
    }
}

void ShellCore::PaintStatus(IPainter& painter, const Palette& pal, const Metrics& mx)
{
    if (m_statusRect.Empty()) return;
    painter.FillRect(m_statusRect, pal.sunken);
    painter.StrokeRect(m_statusRect, pal.border, 1);

    const int pad = mx.unit * 2;
    Rect txtRc = m_statusRect;
    txtRc.left += pad;
    painter.Text(txtRc,(m_status.text).c_str(), (m_status.text).size(),FontRole::Meta,m_status.ok ? pal.text : pal.error,0);

    if (!m_status.extra.empty())
    {
        Rect extRc = m_statusRect;
        extRc.right -= pad;
        extRc.left  = extRc.right - 200;
        painter.Text(extRc,(m_status.extra).c_str(), (m_status.extra).size(),FontRole::Meta,pal.textSub,0);
    }
}

void ShellCore::PaintNav(IPainter& painter, const Palette& pal, const Metrics& mx,
                         const Rect* clip)
{
    if (m_navRect.Empty()) return;
    if (m_navItemRects.empty() && !m_groups.empty()) LayoutNav(mx);

    painter.PushClip(m_navRect);
    painter.FillRect(m_navRect, pal.sidebar);
    painter.StrokeRect(m_navRect, pal.border, 1);

    // 矩形全部来自 LayoutNav：同一套算法，滚动 / DPI 都与命中一致。
    size_t idx = 0;
    for (size_t gi = 0; gi < m_groups.size(); ++gi)
    {
        const ShellNavGroup& g = m_groups[gi];
        if (!g.title.empty())
        {
            const Rect grc = (gi < m_navTitleRects.size())
                           ? m_navTitleRects[gi] : Rect{};
            if (!grc.Empty() && (!clip || Overlaps(*clip, grc)))
                painter.Text(grc,(g.title).c_str(), (g.title).size(),FontRole::Meta,pal.textSub,0);
        }
        for (const auto& it : g.items)
        {
            if (idx >= m_navItemRects.size()) break;
            const Rect irc = m_navItemRects[idx++];

            if (irc.bottom < m_navRect.top || irc.top > m_navRect.bottom) continue;
            // 只重绘与脏区相交的行：一次单项 hover 不该重排整根导航。
            if (clip && !Overlaps(*clip, irc)) continue;

            const bool active = (it.id == m_activeNav);
            // 禁用项不给悬停高亮：规划中的模块点了没反应，高亮会骗人。
            const bool hover  = (it.id == m_hoverNav && !active && !it.disabled);
            if (active || hover)
            {
                // pal.hover(#FAFAFA) 铺在侧栏(#FBFCFD)上等于没有：差 1~3 个
                // 色阶，肉眼看不出来。用 pal.active(#F2F4F7) 才有"指到我了"
                // 的反馈，圆角也和列表行、胶囊保持同一套语言。
                Color bg = active ? pal.primarySoft : pal.active;
                painter.FillRound(irc, 6, bg);
            }
            if (active)                       // 选中项左侧主色强调条
            {
                Rect bar{ irc.left, irc.top + 6, irc.left + 3, irc.bottom - 6 };
                painter.FillRect(bar, pal.primary);
            }

            Color fg = it.disabled ? pal.textDisabled
                     : active ? pal.primaryText : pal.text;
            Rect trc = irc;
            trc.left += mx.unit;
            painter.Text(trc,(it.label).c_str(), (it.label).size(),FontRole::Body,fg,0);

            if (!it.badge.empty())
            {
                Rect brc = irc;
                brc.left = brc.right - 80;
                painter.Text(brc,(it.badge).c_str(), (it.badge).size(),FontRole::Meta,it.badgeOk ? pal.ok : pal.error,0);
            }
        }
    }
    painter.PopClip();
}

} // namespace ui
} // namespace air
