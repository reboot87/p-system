#pragma once
// ============================================================
// ConfigPage — 机器配置
// 服务与进程 / 操作系统 / 处理器与内存 / 显示 / 磁盘 / 网络 /
// 快捷键 / 功能模块，双栏瀑布式卡片
// ============================================================
#include "AirUi.h"
#include "airui/Interaction.h"
#include "../core/SysInfo.h"

namespace arecord { class App; }
using namespace arecord;

class ConfigPage : public air::ui::Page
{
public:
    explicit ConfigPage(App& app) : m_app(app) {}

    const wchar_t* Title() const override    { return L"机器配置"; }
    const wchar_t* NavGlyph() const override { return L"\xE713"; }
    const wchar_t* NavLabel() const override { return L"机器配置"; }

    void OnShow(bool shown) override;
    void OnLayout(const air::ui::Rect& content) override;
    void OnPaint(air::ui::Canvas& g, const air::ui::Rect& content) override;
    bool OnTimer(uintptr_t id) override;
    bool OnMouseDown(air::ui::Point pt) override;
    bool OnMouseUp(air::ui::Point pt) override;
    bool OnMouseMove(air::ui::Point pt) override;
    bool OnMouseLeave() override;
    bool HandCursorAt(air::ui::Point pt) override;
    bool OnMouseWheel(int delta, air::ui::Point pt) override;
    bool OnKey(int vkey) override;

private:
    // 输入回调收到的是**内容区相对坐标**（Shell 已减去 content 原点），
    // 而卡片/热区几何是客户区绝对坐标——命中前统一换算（同 ClipsPage）。
    air::ui::Rect        m_content = {};
    struct CardData
    {
        const wchar_t* glyph;
        const wchar_t* title;
        std::wstring   badge;
        bool           badgeOk;
        std::vector<std::wstring> rows;   // "k\tv\tbar"，bar < 0 表示无进度条
    };

    static int CardHeight(int rowCount)
    {
        // 96 DPI 设计值经 Px() 换算：字体随 DPI 放大后，行距 / 头高必须
        // 同步放大，否则正文会挤在 96 DPI 的固定矩形里相互裁切。
        return air::ui::Px(44) + rowCount * air::ui::Px(26) + air::ui::Px(12);
    }
    void DrawInfoCard(air::ui::Canvas& g, air::ui::Rect rc, const CardData& c);
    void DrawDarkToggle(air::ui::Canvas& g, const air::ui::Rect& content);
    void DrawScrollBar(air::ui::Canvas& g, const air::ui::Rect& content);
    void ClampScroll();
    int  MaxScroll() const;
    void SetScroll(int v);
    void ScrollThumbTo(int thumbTop);
    bool HitScrollBar(air::ui::Point pt) const;
    bool HitDarkToggle(air::ui::Point pt) const;

    App&        m_app;
    SysInfoData m_sys;
    bool        m_sysLoaded = false;

    // 卡片区比可视区高时按滚轮纵向滚动（内容本身仍是双栏瀑布流）。
    int m_scroll   = 0;   // 当前滚动偏移（px，0 = 顶部）
    int m_contentH = 0;   // 双栏布局总高
    int m_viewH    = 0;   // 内容区可视高

    // 滚动条几何（客户区绝对坐标，OnPaint 每帧复算）与拖动状态。
    air::ui::Rect m_rcScrollTrack = {};
    air::ui::Rect m_rcScrollThumb = {};
    bool m_dragScroll = false;
    int  m_dragGrab   = 0;   // 按下点相对滑块顶部的偏移

    // 「暗色模式」开关：Canvas 自绘 + 热区（无 air::ui::WindowHandle，悬停/按下态自管）
    air::ui::Rect        m_rcDarkToggle = {};
    air::ui::Rect        m_rcThemeCard  = {};   // 「显示与外观」卡矩形（OnPaint 内算）
    air::ui::HotState m_darkHot;
    static constexpr int kHotDarkToggle = 200;
};
