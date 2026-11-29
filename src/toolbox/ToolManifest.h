#pragma once
// ============================================================
// AirUI - ToolManifest.h
// 平台无关的工具插件清单（manifest）模型与解析。
//
// 清单是插件 airui_tool_manifest() 返回的 UTF-8 JSON，两个宿主
// （前台 / 后台）都只依赖这一份解析，保证「声明 contexts / load.mode」
// 的语义只有一处实现。这里刻意只依赖标准库，因此可以在 Linux/macOS
// 上编译并跑单元测试（见 tests/test_tool_registry.cpp）。
//
// 只解析本 ABI 关心的字段，未知字段整段跳过：插件可以在清单里带
// 自己的展示信息，不必因为宿主版本旧而失败。
// ============================================================
#include "pluginapi/airui_tool_abi.h"

#include <cstdint>
#include <string>
#include <vector>

namespace arecord {
namespace toolbox {

// 一个上下文的声明。requires 已经翻译成 AIRUI_TOOL_CAP_* 位。
struct ToolContextDecl
{
    AiruiContext  context      = AIRUI_CTX_UI;
    AiruiLoadMode mode         = AIRUI_LOAD_LAZY;
    uint32_t      requiredCaps = 0;     // 不要命名为 requires：C++20 关键字
    bool          persistent   = false; // service 侧是否随服务常驻
};

struct ToolManifest
{
    int         schema = 0;
    std::string id;
    std::string name;
    std::string version;
    uint32_t    abi = 0;

    std::vector<ToolContextDecl> contexts;
    std::string navGroup;
    std::string navLabel;
    int         navOrder = 0;
    std::vector<std::string> commands;

    bool HasContext(AiruiContext context) const;
    const ToolContextDecl* FindContext(AiruiContext context) const;
    uint32_t RequiresFor(AiruiContext context) const;

    // 解析并校验。失败时 error 是可读原因（中文，直接写日志/管理页），
    // 且 out 保持未修改。
    static bool Parse(const char* utf8, ToolManifest& out, std::string& error);
};

// manifest 里 requires 用的字符串名 <-> 能力位。未知名字返回 0 并
// 由 Parse 报错，避免插件声明了宿主不认识的能力却被静默放行。
uint32_t CapsFromName(const std::string& name);
const char* ContextName(AiruiContext context);
const char* LoadModeName(AiruiLoadMode mode);

} // namespace toolbox
} // namespace arecord
