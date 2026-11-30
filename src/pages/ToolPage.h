#pragma once
// ============================================================
// ToolPage — 外部工具插件的通用占位页
//
// v1.0 的导航接入第一步：manifest 声明了 nav.label 的 ui 工具会出现在
// 侧栏，点击后用本页展示它的身份信息。真正的 ToolPageAdapter（列表 /
// 表单 / 自定义绘制）在后续批次接入，这里先把「按页打开」跑通。
// ============================================================
#include "AirUi.h"
#include "toolbox/ToolCatalog.h"

#include <string>

class ToolPage : public air::ui::Page
{
public:
    ToolPage() = default;

    // 切换到某个工具：只改展示数据，不碰插件实例（实例化时机由后续
    // eager / lazy 策略负责）。
    void Select(const arecord::toolbox::ToolDescriptor& tool);

    const wchar_t* Title() const override    { return m_title.c_str(); }
    const wchar_t* NavGlyph() const override { return L"\xE8B7"; }
    const wchar_t* NavLabel() const override { return m_title.c_str(); }

    void OnLayout(const air::ui::Rect& content) override;
    void OnPaint(air::ui::Canvas& g, const air::ui::Rect& content) override;

private:
    std::wstring m_title = L"工具";
    std::wstring m_id;
    std::wstring m_group;
    std::wstring m_mode;
    std::wstring m_commands;
    air::ui::Rect m_content = {};
};
