#pragma once
// ============================================================
// AirUI - ToolCatalog.h
// 平台无关的「工具 → 导航」投影。
//
// 注册表记录的是发现结果（含失败项、后台项、双上下文），导航只该看到
// 其中一小部分：声明了 nav.label 的前台工具。把这条过滤与排序规则放在
// core 侧，是因为它必须与平台无关——Linux/macOS 的单元测试和未来的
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
    std::string              title;   // 空串 = 未分组
    std::vector<ToolDescriptor> items;
};

// 由注册表的 ui 条目生成导航分组。纯函数、无副作用，输入不变则输出稳定。
std::vector<ToolNavGroup> BuildToolNav(const ToolRegistry& registry);

// 组内查找（命中返回指针，否则 nullptr）。管理页与命令分发用。
const ToolDescriptor* FindToolDescriptor(const std::vector<ToolNavGroup>& groups,
                                         const std::string& id);

} // namespace toolbox
} // namespace arecord
