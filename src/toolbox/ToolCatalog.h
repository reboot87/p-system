#pragma once
// ============================================================
// AirUI - ToolCatalog.h
// 平台无关的「工具 → 导航」投影。
//
// 注册表记录的是发现结果（含失败项、后台项、双上下文），导航只该看到
// 其中一小部分：声明了 nav.label 的前台工具。把这条过滤与排序规则放在
// 这里，是因为它必须与平台无关——Linux/macOS 的单元测试和未来的
// 管理页/导航共用同一份实现，避免"测试通过、界面顺序却不同"。
//
// 规则（与 docs/toolbox-plugin-plan.md v1.0 一致）：
//   - 只看 ui 上下文；service-only 插件永远不占导航项；
//   - 只有 manifest 显式给了 nav.label 才算 opt-in，回退到 name 会把
//     纯后台工具也画进侧栏；
//   - unavailable（位数/ABI/坏 DLL 等）不进导航，但仍留在注册表供
//     管理页显示失败原因；
//   - 组按组内最小 order 排序、同序按标题；组内按 (order, id) 排序，
//     保证两次扫描同一目录得到同样的侧栏。
// ============================================================
#include "pluginapi/airui_tool_abi.h"
#include "toolbox/ToolRegistry.h"

#include <string>
#include <vector>

namespace arecord {
namespace toolbox {

// 一个前台工具在导航里的投影。commands 原样保留：宿主按字符串 key
// 订阅命令，不把插件命令编进编译期 id 枚举。
struct ToolDescriptor
{
    std::string              id;
    std::string              label;   // nav.label（页面标题）
    std::string              group;   // nav.group（空串 = 未分组）
    int                      order = 0;
    AiruiLoadMode            mode  = AIRUI_LOAD_LAZY;
    std::vector<std::string> commands;
};

struct ToolNavGroup
{
    std::string                 title;   // 空串 = 未分组
    std::vector<ToolDescriptor> items;
};

// 导航投影对象：持有从注册表派生出的分组快照，行为（重建 / 查找）
// 内聚在类里，而不是散落的自由函数。
//
// 快照语义是有意的：导航在一次扫描结束后才重建，UI 线程读 Groups()
// 期间不会因为后台再注册而看到半个目录。
class ToolCatalog
{
public:
    ToolCatalog() = default;
    explicit ToolCatalog(const ToolRegistry& registry) { Rebuild(registry); }

    // 从注册表重建快照。输入不变时输出逐项稳定。
    void Rebuild(const ToolRegistry& registry);

    const std::vector<ToolNavGroup>& Groups() const { return m_groups; }
    bool Empty() const { return m_groups.empty(); }

    // 命中返回指向内部条目的指针（生命周期同本对象），否则 nullptr。
    const ToolDescriptor* Find(const std::string& id) const;

private:
    std::vector<ToolNavGroup> m_groups;
};

} // namespace toolbox
} // namespace arecord
