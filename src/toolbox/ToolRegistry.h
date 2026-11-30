#pragma once
// ============================================================
// AirUI - ToolRegistry.h
// 平台无关的工具插件注册表。
//
// 照 PainterRegistry 的形状：按 id 注册、同键替换、Available() 探测、
// LastError() 记录降级原因；扩展点是把键从 id 变成 (id, context)，
// 因为同一份 DLL 会被前台和后台两个进程分别加载成独立实例。
//
// 这里只存"发现结果"，不持有 DLL 句柄：句柄、实例与软卸载都在
// Windows 侧的 ToolLoader。管理页 / 导航都读这张表，所以它必须能在
// Linux/macOS 上编译并单元测试。
// ============================================================
#include "pluginapi/airui_tool_abi.h"

#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace arecord {
namespace toolbox {

struct ToolEntry
{
    std::string id;
    std::string name;
    std::string version;
    std::string path;                       // DLL 路径（UTF-8，仅展示/日志用）

    AiruiContext  context      = AIRUI_CTX_UI;
    AiruiLoadMode declaredMode = AIRUI_LOAD_LAZY;   // 插件声明
    AiruiLoadMode actualMode   = AIRUI_LOAD_LAZY;   // 宿主实际采用（覆盖必须可见）

    uint32_t      requiredCaps = 0;         // AIRUI_TOOL_CAP_* 位（本上下文）
    bool          available    = false;
    std::string   lastError;                // 不可用时的可读原因

    // manifest 的 nav 段原样带出来：导航投影（ToolCatalog）只读这里，
    // 不再回头去解析一遍清单。navLabel 为空表示插件没有要求导航项。
    std::string   navGroup;
    std::string   navLabel;
    int           navOrder     = 0;

    std::vector<std::string> commands;
};

class ToolRegistry
{
public:
    using LogFn = std::function<void(const std::string&)>;

    // 宿主日志钩子。每条以 "[tool] " 开头，方便与现有 client.log 对齐。
    void SetLog(LogFn log) { m_log = std::move(log); }
    void Log(const std::string& line) const { if (m_log) m_log(line); }

    // 同 (id, context) 视为替换，保留首次出现的顺序，返回最终条目。
    // 替换而不是追加：重复扫描同一目录时列表不会膨胀。
    const ToolEntry& Register(ToolEntry entry);

    bool Available(const std::string& id, AiruiContext context) const;

    // 找不到时返回 nullptr；LastError 返回空串而不是抛异常。
    const ToolEntry* Find(const std::string& id, AiruiContext context) const;
    const std::string& LastError(const std::string& id, AiruiContext context) const;

    // 按注册顺序返回某个上下文的条目（管理页与导航直接用）。
    std::vector<ToolEntry> List(AiruiContext context) const;
    std::vector<ToolEntry> All() const;
    std::size_t Count() const { return m_entries.size(); }

    // 清空发现结果（不涉及 DLL，重新扫描前用）。
    void Clear();

private:
    std::vector<ToolEntry> m_entries;
    LogFn                  m_log;
};

} // namespace toolbox
} // namespace arecord
