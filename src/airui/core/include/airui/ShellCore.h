#pragma once
// ============================================================
// AirUI - ShellCore.h
// Platform-free shell state for Caption / NavBar / StatusBar.
// Phase 1: core owns state & layout, backend owns pixels.
// ============================================================
#include "airui/types.h"
#include "airui/hal.h"
#include "airui/Theme.h"

#include <string>
#include <vector>

namespace air {
namespace ui {

struct ShellNavItem
{
    int id = -1;
    std::wstring label;
    bool disabled = false;
    std::wstring badge;
    bool badgeOk = true;
};

struct ShellNavGroup
{
    std::wstring title;
    std::vector<ShellNavItem> items;
};

struct CaptionState
{
    std::wstring title;
    std::wstring subtitle;
    std::wstring badge;
    bool badgeOk = true;
};

struct StatusState
{
    std::wstring text;
    bool ok = true;
    std::wstring extra;
};

// ------------------------------------------------------------
// 导航行布局（paint 与命中必须用同一套矩形）
// ------------------------------------------------------------
// 默认外壳的紧凑侧栏与 core-shell 预览的宽松侧栏只差这些间距 / 行高
// 取法，算法本身相同。抽成参数后两边共用 ComputeNavLayout，避免
// 「画在一处、点掉另一处」这类只有肉眼能发现的漂移。
struct NavLayoutStyle
{
    int topPad       = 0;   // 导航区顶部到首个标题 / 条目的留白
    int leftPad      = 0;   // 条目左内缩（相对导航区左侧）
    int rightPad     = 0;   // 条目右内缩（相对导航区右侧）
    int titleLeft    = 0;   // 标题左内缩（绝对值，不是相对 leftPad）
    int titleRight   = 0;   // 标题右内缩
    int titleH       = 0;   // 标题绘制矩形高度
    int titleAdvance = 0;   // 标题之后 y 的推进量（行高 + 与首个条目的间隙）
    int itemGap      = 0;   // 相邻条目之间的垂直间隙
    int groupGap     = 0;   // 分组末尾的垂直间隙
    int bottomPad    = 0;   // 内容总高之后的留白
};

// 布局输入只需「分组是否有标题 + 条目 id」，不复制业务字段。
struct NavLayoutGroup
{
    bool hasTitle = false;
    std::vector<int> itemIds;
};

// 一次布局的结果。itemRects / itemIds 与展平后的条目一一对应；
// titleRects 与 groups 一一对应，无标题的分组是空矩形。
struct NavLayout
{
    std::vector<Rect> itemRects;
    std::vector<int>  itemIds;
    std::vector<Rect> titleRects;
    int contentH = 0;
};

// 共享的导航布局算法。scroll 只平移矩形，不改变内容总高。
NavLayout ComputeNavLayout(const Rect& navRect,
                           const std::vector<NavLayoutGroup>& groups,
                           const Metrics& mx,
                           const NavLayoutStyle& style,
                           int scroll = 0);

// 默认后端的紧凑侧栏：固定像素、无滚动，与历史像素逐点一致。
NavLayoutStyle CompactNavStyle();
// core-shell 预览的宽松侧栏：间距取 8px 栅格，支持滚动。
NavLayoutStyle RoomyNavStyle(const Metrics& mx);

class ShellCore
{
public:
    ShellCore() = default;

    // --- Nav ---
    void SetNavGroups(std::vector<ShellNavGroup> groups);
    void SetActiveNav(int id);
    void SetNavBadge(int id, const std::wstring& text, bool ok);
    int  ActiveNav() const { return m_activeNav; }

    // --- Caption / Status ---
    void SetCaption(const CaptionState& cs) { m_caption = cs; }
    void SetStatus(const StatusState& ss) { m_status = ss; }

    // Read-only views: the backend renders pixels from these states
    // instead of keeping its own duplicate copies.
    const CaptionState& Caption() const { return m_caption; }
    const StatusState&  Status()  const { return m_status; }
    const std::vector<ShellNavGroup>& NavGroups() const { return m_groups; }

    // --- Layout ---
    // The backend supplies the geometry it actually draws, so the
    // platform-free hit test and ContentRect never drift from pixels.
    // captionActionW: width reserved on the right of the caption bar for
    // backend-owned chrome actions (e.g. the renderer switch button), so
    // the badge never overlaps them. 0 = no reserved area.
    void SetShellGeometry(int captionH, int statusH, int navW,
                          int captionActionW = 0);
    void Layout(const Rect& client);
    Rect NavRect() const     { return m_navRect; }
    Rect CaptionRect() const { return m_captionRect; }
    Rect StatusRect() const  { return m_statusRect; }
    Rect ContentRect() const { return m_contentRect; }

    // Read-only layout views. A backend may need them to overlay a text
    // layer on top of the geometry it drew (see Shell::DrawCoreChromeText).
    const std::vector<Rect>& NavItemRects() const { return m_navItemRects; }
    const std::vector<int>&  NavItemIds()   const { return m_navItemIds; }

    // --- Hit test / hover (platform free, for backends to forward events) ---
    int  HitTestNav(const Point& p) const;   // nav item id, or -1
    void SetNavHover(int id) { m_hoverNav = id; }
    int  NavHover() const { return m_hoverNav; }

    // --- Nav scroll (items may not fit the nav height) ---
    void ScrollNav(int delta);               // + scrolls content down
    int  NavScroll() const    { return m_navScroll; }
    int  NavScrollMax() const { return m_navScrollMax; }

    // --- Paint ---
    // clip (optional) is the dirty rectangle the backend is repainting, in
    // shell coordinates. Bands and nav rows that cannot intersect it are
    // skipped: a one-row hover then costs one row instead of every visible
    // nav item. nullptr means "repainting everything".
    void Paint(IPainter& painter, const Palette& pal, const Metrics& mx,
               const Rect* clip = nullptr);

private:
    void PaintCaption(IPainter& painter, const Palette& pal, const Metrics& mx);
    void PaintStatus(IPainter& painter, const Palette& pal, const Metrics& mx);
    void PaintNav(IPainter& painter, const Palette& pal, const Metrics& mx,
                  const Rect* clip);
    void LayoutNav(const Metrics& mx);

    std::vector<ShellNavGroup> m_groups;
    // 布局用的精简视图（与 m_groups 同序同步，见 SetNavGroups）。
    std::vector<NavLayoutGroup> m_layoutGroups;
    int m_activeNav = -1;
    int m_hoverNav  = -1;

    CaptionState m_caption;
    StatusState  m_status;

    Rect m_navRect;
    Rect m_captionRect;
    Rect m_statusRect;
    Rect m_contentRect;

    int m_captionH = 36;
    int m_statusH  = 24;
    int m_navW     = 220;
    int m_captionActionW = 0;

    std::vector<Rect> m_navItemRects;   // parallel to flattened nav items
    std::vector<int>  m_navItemIds;
    std::vector<Rect> m_navTitleRects;  // parallel to m_groups (empty = no title)
    int m_navScroll    = 0;
    int m_navScrollMax = 0;
    int m_navContentH  = 0;
};

} // namespace ui
} // namespace air
