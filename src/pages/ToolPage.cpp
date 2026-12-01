// ============================================================
// ToolPage — 外部工具插件的通用占位页
// ============================================================
#include "ToolPage.h"

#include "ipc/Ipc.h"

using namespace air::ui;
using namespace arecord::toolbox;

namespace {

const wchar_t* ModeText(AiruiLoadMode mode)
{
    switch (mode) {
    case AIRUI_LOAD_EAGER:      return L"eager · 启动即加载";
    case AIRUI_LOAD_BACKGROUND: return L"background · 后台预加载";
    default:                    return L"lazy · 首次进入时加载";
    }
}

std::wstring JoinCommands(const std::vector<std::string>& commands)
{
    std::wstring out;
    for (const std::string& command : commands) {
        if (!out.empty()) out += L", ";
        out += ipc::Utf8ToWide(command);
    }
    if (out.empty()) out = L"（未声明）";
    return out;
}

} // namespace

void ToolPage::Select(const ToolDescriptor& tool)
{
    const std::wstring label = ipc::Utf8ToWide(tool.label);
    const std::wstring id    = ipc::Utf8ToWide(tool.id);
    m_title    = label.empty() ? id : label;
    m_id       = id;
    m_group    = tool.group.empty() ? L"（未分组）" : ipc::Utf8ToWide(tool.group);
    m_mode     = ModeText(tool.mode);
    m_commands = JoinCommands(tool.commands);
}

void ToolPage::OnLayout(const Rect& content)
{
    m_content = content;
}

void ToolPage::OnPaint(Canvas& g, const Rect& content)
{
    const Palette& p = Pal();
    const Metrics& m = Mx();

    const int top = content.top + Px(2);
    // 244（96 DPI 设计值）：4 行身份信息（78 + 4*28 = 190）之后还要给
    // 页脚留出空间；旧的 214 会让页脚压住「可用命令」这一行。
    Rect card = { content.left, top, content.right, top + Px(244) };
    g.FillRound(card, p.surface, m.radiusCard);
    g.Stroke(card, p.split, m.radiusCard);

    // 图标块 + 标题 + 右上角「外部工具」标签
    Rect ic = { card.left + Px(16), card.top + Px(16),
                card.left + Px(52), card.top + Px(52) };
    g.IconTile(ic, L"\xE8B7", FontRole::IconLarge,
               p.primarySoft, p.primary, Px(8));

    Rect rcTitle = { ic.right + Px(12), card.top + Px(16),
                     card.right - Px(120), card.top + Px(40) };
    g.Text(rcTitle, m_title, FontRole::Title, p.text,
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS |
           DT_NOPREFIX);

    Rect rcSub = { ic.right + Px(12), card.top + Px(40),
                   card.right - Px(120), card.top + Px(58) };
    g.Text(rcSub, L"外部工具插件 · 通用页面", FontRole::Meta, p.textFaint,
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    g.PillRight(card.right - Px(16), card.top + Px(18), L"插件", FontRole::Meta,
                p.primarySoft, p.primaryText);

    // 身份信息：两列，键在左、值在右
    int y = card.top + Px(78);
    const struct { const wchar_t* key; const std::wstring* value; } rows[] = {
        { L"插件 ID",  &m_id },
        { L"导航分组", &m_group },
        { L"加载方式", &m_mode },
        { L"可用命令", &m_commands },
    };
    for (const auto& row : rows) {
        Rect rcKey = { card.left + Px(18), y, card.left + Px(118), y + Px(24) };
        g.Text(rcKey, row.key, FontRole::Meta, p.textFaint,
               DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

        Rect rcVal = { card.left + Px(126), y, card.right - Px(18),
                       y + Px(24) };
        g.Text(rcVal, *row.value, FontRole::Body, p.text,
               DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS |
               DT_NOPREFIX);
        y += Px(28);
    }

    // 页脚说明：让用户知道插件已进入导航，但界面适配还在后续批次
    Rect foot = { card.left + Px(18), card.bottom - Px(42),
                  card.right - Px(18), card.bottom - Px(16) };
    g.Text(foot,
           L"该工具的页面适配尚未接入（v1.0 后续批次）；当前已证明导航与"
           L"页面注册由 manifest 驱动。",
           FontRole::Meta, p.textFaint,
           DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS |
           DT_NOPREFIX);
}
