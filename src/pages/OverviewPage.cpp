#include "OverviewPage.h"
#include "NeutralWin32.h"
#include "core/App.h"
#include "core/Format.h"
#include "core/UiEntry.h"

using namespace air::ui;
using namespace arecord;

// 服务离线横幅高度（96 DPI 设计值，绘制时经 Px() 换算）。
static constexpr int kBannerDesignH = 28;

void OverviewPage::OnShow(bool shown)
{
    // 切回总览页时也走统一刷新：这里画的是共享快照（总数 / 今日 / 最近动态），
    // 只 RefreshStats() 不会更新「最近动态」，也不会同步侧栏角标。
    if (shown) m_app.RefreshData();
}

void OverviewPage::OnLayout(const air::ui::Rect& content)
{
    m_content = content;
    m_bannerH = m_app.IsServiceOffline() ? Px(kBannerDesignH) : 0;
    // 离线时顶部让出横幅高度，卡片整体下移
    int y = content.top + m_bannerH;

    int x0 = content.left;
    int x1 = content.right;
    int W  = x1 - x0;
    int cardW = (W - Px(24)) / 3;
    int cardH = Px(188);

    m_rcModCard[0] = { x0, y, x0 + cardW, y + cardH };
    m_rcModCard[1] = { x0 + cardW + Px(12), y,
                       x0 + cardW * 2 + Px(12), y + cardH };
    m_rcModCard[2] = { x0 + cardW * 2 + Px(24), y, x1, y + cardH };
}

void OverviewPage::DrawModuleCard(Canvas& g, air::ui::Rect r, int idx,
                                  const wchar_t* glyph,
                                  air::ui::Color icBg, air::ui::Color icTx,
                                  const wchar_t* name, const wchar_t* desc,
                                  const std::wstring& number, const wchar_t* unit,
                                  const wchar_t* badge, bool off, bool badgeOk,
                                  bool hover)
{
    const Palette& p = Pal();
    const Metrics& m = Mx();
    m_rcModCard[idx] = r;

    // 整张卡片就是按钮：悬停时描边提主色 + 一圈外环，比只换底色更容易
    // 被认成"这里能点"。规划中的模块不给悬停反馈，避免误导。
    g.FillRound(r, p.surface, m.radiusCard);
    g.Stroke(r, hover ? p.hoverBorder : p.split, m.radiusCard);
    if (hover) {
        air::ui::Rect ring = { r.left - 1, r.top - 1, r.right + 1, r.bottom + 1 };
        g.Stroke(ring, p.selectRing, m.radiusCard + 1);
    }

    // 图标块 40px（96 DPI 设计值）
    air::ui::Rect ic = { r.left + Px(16), r.top + Px(16),
                         r.left + Px(56), r.top + Px(56) };
    g.IconTile(ic, glyph, FontRole::IconLarge, icBg, icTx, Px(10));

    // 右上角状态
    g.PillRight(r.right - Px(16), r.top + Px(16), badge, FontRole::Meta,
                badgeOk ? p.okSoft : RGB(239, 241, 244),
                badgeOk ? p.okText : RGB(143, 149, 158));

    // 名称 + 描述
    air::ui::Rect rcName = { r.left + Px(16), r.top + Px(64),
                             r.right - Px(16), r.top + Px(86) };
    g.Text(rcName, name, FontRole::Title, off ? p.textFaint : p.text,
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    air::ui::Rect rcDesc = { r.left + Px(16), r.top + Px(88),
                             r.right - Px(16), r.top + Px(108) };
    g.Text(rcDesc, desc, FontRole::Meta, p.textFaint,
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS |
           DT_NOPREFIX);

    // 大数字 + 单位
    air::ui::Rect rcNum = { r.left + Px(16), r.top + Px(114),
                            r.right - Px(16), r.top + Px(148) };
    g.Text(rcNum, number, FontRole::Display, off ? p.textFaint : p.text,
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    int numW = g.MeasureWidth(number, FontRole::Display);
    air::ui::Rect rcUnit = { r.left + Px(16) + numW + Px(8),
                             r.top + Px(114), r.right - Px(16),
                             r.top + Px(148) };
    g.Text(rcUnit, unit, FontRole::Meta, p.textFaint,
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS |
           DT_NOPREFIX);

    // 底部入口
    air::ui::Rect rcLink = { r.left + Px(16), r.top + Px(154),
                             r.right - Px(16), r.top + Px(176) };
    g.Text(rcLink, off ? L"敬请期待" : L"进入模块 →", FontRole::Button,
           off ? RGB(169, 174, 184) : (hover ? p.primary : p.primaryText),
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
}

void OverviewPage::OnPaint(Canvas& g, const air::ui::Rect& content)
{
    const Palette& p = Pal();
    const Metrics& m = Mx();
    m_content = content;
    // 离线态实时切换：横幅出现/消失时内容同步下移
    m_bannerH = m_app.IsServiceOffline() ? Px(kBannerDesignH) : 0;
    if (m_bannerH > 0) {
        air::ui::Rect banner = { content.left, content.top,
                        content.right, content.top + m_bannerH };
        DrawOfflineBanner(g, banner);
    }

    int x0 = content.left;
    int x1 = content.right;
    int W  = x1 - x0;
    int cardW = (W - Px(24)) / 3;
    int cardH = Px(188);
    int y  = content.top + m_bannerH;

    // 卡片矩形（绝对坐标，同时供命中测试使用）
    m_rcModCard[0] = { x0, y, x0 + cardW, y + cardH };
    m_rcModCard[1] = { x0 + cardW + Px(12), y,
                       x0 + cardW * 2 + Px(12), y + cardH };
    m_rcModCard[2] = { x0 + cardW * 2 + Px(24), y, x1, y + cardH };

    const ServiceStats& st = m_app.Stats();

    std::wstring clipNum =
        st.total >= 0 ? std::to_wstring((long)st.total) : L"—";
    std::wstring clipUnit = st.today > 0
        ? L"条记录 · 今日 +" + std::to_wstring((long)st.today)
        : L"条记录";

    DrawModuleCard(g, m_rcModCard[0], 0,
                   L"\xE8C8", p.primarySoft, p.primary,
                   L"剪贴板监控", L"自动记录剪贴板内容，支持搜索与备注",
                   clipNum, clipUnit.c_str(), L"运行中", false, true,
                   m_hoverCard == 0);

    DrawModuleCard(g, m_rcModCard[1], 1,
                   L"\xE8B7", RGB(230, 244, 241), RGB(15, 163, 127),
                   L"文件监控", L"监控指定目录的新增 / 修改 / 删除",
                   L"—", L"未启用", L"规划中", true, false, false);

    DrawModuleCard(g, m_rcModCard[2], 2,
                   L"\xE749", RGB(243, 238, 255), RGB(123, 97, 255),
                   L"打印监控", L"记录本机打印任务与文档信息",
                   L"—", L"未启用", L"规划中", true, false, false);

    // ---- 最近动态 ----
    int y2 = y + cardH + Px(16);
    air::ui::Rect rcAct = { x0, y2, x1, content.bottom };
    g.FillRound(rcAct, p.surface, m.radiusLg);
    g.Stroke(rcAct, p.split, m.radiusLg);

    air::ui::Rect rcHead = { x0 + Px(16), y2 + Px(12),
                             x1 - Px(16), y2 + Px(32) };
    g.Text(rcHead, L"最近动态 · 全部模块", FontRole::Section, p.text,
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    const std::vector<UiEntry>& entries = m_app.Entries();
    int ry = y2 + Px(42);
    int rows = 0;
    for (size_t i = 0; i < entries.size() && rows < 7; ++i, ++rows) {
        const UiEntry& e = entries[i];
        int rowBottom = ry + Px(34);
        if (rowBottom > rcAct.bottom - Px(4)) break;

        // 图标块 26px
        air::ui::Rect ic = { x0 + Px(16), ry + Px(4),
                             x0 + Px(42), ry + Px(30) };
        bool manual = (e.source == L"Manual");
        g.IconTile(ic, manual ? L"\xE70F" : L"\xE8C8",
                   FontRole::Icon, p.iconTile,
                   manual ? RGB(123, 97, 255) : p.primary, Px(6));

        // 内容
        air::ui::Rect rcTxt = { x0 + Px(52), ry, x1 - Px(230), ry + Px(34) };
        g.TextRow(rcTxt, gfx::OneLine(e.content), FontRole::Body, p.text);

        // 模块标签
        int px = g.Tag(x1 - Px(220), ry + Px(7), L"剪贴板", FontRole::Meta,
                       p.primarySoft, p.primaryText, m.tagH);

        // 时间
        air::ui::Rect rcTime = { px + Px(12), ry, x1 - Px(16), ry + Px(34) };
        g.Text(rcTime, fmt::RelTime(e.createdAt), FontRole::Meta,
               RGB(169, 174, 184),
               DT_SINGLELINE | DT_RIGHT | DT_VCENTER | DT_NOPREFIX);

        // 虚线分隔
        g.HLineDashed(x0 + Px(16), x1 - Px(16), rowBottom, RGB(224, 228, 233));
        ry = rowBottom;
    }

    if (!rows) {
        air::ui::Rect rcEmpty = { x0 + Px(16), ry + Px(8),
                                  x1 - Px(16), rcAct.bottom - Px(8) };
        g.Text(rcEmpty, L"暂无记录 —— 复制任意文字将自动出现在这里",
               FontRole::Meta, p.textFaint,
               DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    }
}

bool OverviewPage::OnMouseDown(air::ui::Point pt)
{
    // Shell 传的是相对内容区坐标；卡片矩形是客户区绝对坐标
    air::ui::Point abs = { pt.x + m_content.left, pt.y + m_content.top };
    if (arecord::detail::Hit(m_rcModCard[0], abs)) {
        m_shell->SwitchPage(1);
        return true;
    }
    return true;   // 总览页吞掉内容区点击，避免穿透到别处
}

bool OverviewPage::OnMouseMove(air::ui::Point pt)
{
    air::ui::Point abs = { pt.x + m_content.left, pt.y + m_content.top };
    // 只有「剪贴板监控」是真能进的；另外两张是规划中，悬停高亮会骗人。
    const int card = arecord::detail::Hit(m_rcModCard[0], abs) ? 0 : -1;
    if (card == m_hoverCard) return false;
    m_hoverCard = card;
    return true;
}

bool OverviewPage::HandCursorAt(air::ui::Point pt)
{
    air::ui::Point abs = { pt.x + m_content.left, pt.y + m_content.top };
    return arecord::detail::Hit(m_rcModCard[0], abs) != FALSE;
}

bool OverviewPage::OnMouseLeave()
{
    if (m_hoverCard == -1) return false;
    m_hoverCard = -1;
    return true;
}

// 服务离线横幅：内容区顶部一条全宽红色告警条（红色底 + 白字）。
void OverviewPage::DrawOfflineBanner(Canvas& g, const air::ui::Rect& banner)
{
    const Palette& p = Pal();
    g.Fill(banner, p.error);
    air::ui::Rect rcTxt = { banner.left + Px(14), banner.top,
                            banner.right - Px(14), banner.bottom };
    g.Text(rcTxt, L"服务不可用 · 剪贴板记录暂存本地 · 恢复后自动同步",
           FontRole::Body, p.textInverse,
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
}
