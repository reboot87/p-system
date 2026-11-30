#pragma once
// ============================================================
// AirUI - PluginHost.h (Windows)
//
// 工具插件宿主：把「扫描目录 -> 按上下文过滤 -> 装载/实例化」这一条
// 固定流程包成一个小对象。前台与后台各持有一个实例，只传入自己的
// AiruiContext 与真实能力位；DLL 句柄、实例与软卸载都留在 ToolLoader。
//
// 目录来源优先级（先命中者生效）：
//   1) SetDirectory() 显式覆盖
//   2) 环境变量 AIRUI_TOOL_DLL：目录或单个 DLL 文件
//   3) <exe 目录>\plugins
// 相对路径一律按 exe 目录解析。
//
// 默认目录不存在时 Start() 返回 0 且不写任何日志：没装插件的宿主
// 行为必须与引入插件系统之前完全一致。
// ============================================================
#include "pluginapi/airui_tool_abi.h"
#include "toolbox/ToolLoader.h"
#include "toolbox/ToolRegistry.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

namespace arecord {
namespace toolbox {

class PluginHost
{
public:
    using LogFn = std::function<void(const std::string&)>;

    // 插件 toast 回调。UTF-8 文本原样带出，编码转换留给宿主。
    using ToastFn = std::function<void(const std::string& title,
                                       const std::string& body,
                                       int kind)>;

    // 服务端沿用默认值；前台显式传 AIRUI_CTX_UI。
    explicit PluginHost(AiruiContext context = AIRUI_CTX_SERVICE);
    ~PluginHost();

    PluginHost(const PluginHost&) = delete;
    PluginHost& operator=(const PluginHost&) = delete;

    // 日志钩子：装载器与注册表的每条 [tool] 行以及插件自己的 log() 都走它。
    // 注入而不是直连 diag，测试可以完全脱离日志文件断言行为。
    void SetLog(LogFn log);

    // 没有设置 toast 回调时不声明 AIRUI_TOOL_CAP_TOAST，依赖它的插件
    // 会按「缺少宿主能力」被拒，而不是拿到空函数指针。
    void SetToast(ToastFn toast);

    // 宿主 exe 所在目录（不要求带尾部分隔符）。为空时退化为当前模块目录。
    void SetExeDir(const std::wstring& exeDir);

    // 显式覆盖扫描目标：目录或单个 DLL 文件；空串表示回到默认规则。
    void SetDirectory(const std::wstring& path);

    // 扫描并装载本上下文的插件，返回本次装载成功的数量。
    // 重复调用返回 0：必须先 Stop() 释放上一轮。
    std::size_t Start();

    // 逆序 destroy 全部实例（软卸载，不 FreeLibrary）。注册表保留到下一次
    // Start() 开头清空，便于 Stop 之后仍能查看「谁被拒、为什么」。
    void Stop();

    bool        Running() const { return m_running; }
    AiruiContext Context() const { return m_context; }
    std::size_t LoadedCount() const;
    bool IsInstantiated(const std::string& id, AiruiContext context) const;

    const ToolRegistry& Registry() const { return m_registry; }

    // 解析后的扫描目标（绝对路径）；Start 之前也可调用，便于诊断。
    std::wstring Target() const;

private:
    static void AIRUI_TOOL_CALL HostLog(void* ctx, int level, const char* utf8);
    static void* AIRUI_TOOL_CALL HostAlloc(void* ctx, size_t bytes);
    static void AIRUI_TOOL_CALL HostFree(void* ctx, void* block);
    static void AIRUI_TOOL_CALL HostToast(void* ctx, const char* title,
                                          const char* body, int kind);

    void LogLine(const std::string& line) const { if (m_log) m_log(line); }
    void Scan(const std::wstring& target, std::size_t& loaded);
    void LoadFile(const std::wstring& file, std::size_t& loaded);
    bool HasExplicitTarget() const;

    ToolRegistry                m_registry;
    std::unique_ptr<ToolLoader> m_loader;
    LogFn                       m_log;
    ToastFn                     m_toast;
    std::wstring                m_exeDir;
    std::wstring                m_override;
    AiruiContext                m_context;
    bool                        m_running = false;
};

} // namespace toolbox
} // namespace arecord
