#pragma once
// ============================================================
// AirUI - CollectorPluginHost.h (Windows)
//
// 后台采集宿主：把「扫描目录 -> 过滤 service 上下文 -> 常驻实例」
// 这一条固定流程包成一个小对象，供 airecordd 在服务启动时挂载。
//
// 与前台不同，服务不需要导航或事件循环：只要声明自己真实拥有的
// 能力位（log + alloc），把声明了 service 的插件按清单里的大小写
// eager/lazy 装起来即可。lazy 在服务侧本来就是清单错误，装载器会拒。
//
// 目录来源优先级（先命中者生效）：
//   1) SetDirectory() 显式覆盖
//   2) 环境变量 AIRUI_TOOL_DLL：目录或单个 DLL 文件
//   3) <exe 目录>\plugins
// 相对路径一律按 exe 目录解析。
//
// 默认目录不存在时 Start() 返回 0 且不写任何日志：没装插件的服务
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

class CollectorPluginHost
{
public:
    using LogFn = std::function<void(const std::string&)>;

    CollectorPluginHost();
    ~CollectorPluginHost();

    CollectorPluginHost(const CollectorPluginHost&) = delete;
    CollectorPluginHost& operator=(const CollectorPluginHost&) = delete;

    // 日志钩子：装载器与注册表的每条 [tool] 行以及插件自己的 log() 都走它。
    // 注入而不是直连 diag，测试可以完全脱离日志文件断言行为。
    void SetLog(LogFn log);

    // 宿主 exe 所在目录（不要求带尾部分隔符）。为空时退化为当前目录。
    void SetExeDir(const std::wstring& exeDir);

    // 显式覆盖扫描目标：目录或单个 DLL 文件；空串表示回到默认规则。
    void SetDirectory(const std::wstring& path);

    // 扫描并装载 service 上下文插件，返回本次装载成功（实例可用）的数量。
    // 重复调用返回 0：必须先用 Stop() 释放上一轮。
    std::size_t Start();

    // 逆序 destroy 全部实例（软卸载，不 FreeLibrary）。注册表保留到下次
    // Start() 开头清空，便于 Stop 之后仍能查看 "谁被拒、为什么"。
    void Stop();

    bool        Running() const { return m_running; }
    std::size_t LoadedCount() const;
    bool IsInstantiated(const std::string& id, AiruiContext context) const;

    const ToolRegistry& Registry() const { return m_registry; }

    // 解析后的扫描目标（绝对路径）；Start 之前也可调用，便于诊断。
    std::wstring Target() const;

private:
    static void AIRUI_TOOL_CALL HostLog(void* ctx, int level, const char* utf8);
    static void* AIRUI_TOOL_CALL HostAlloc(void* ctx, size_t bytes);
    static void AIRUI_TOOL_CALL HostFree(void* ctx, void* block);

    void LogLine(const std::string& line) const { if (m_log) m_log(line); }
    void Scan(const std::wstring& target, std::size_t& loaded);
    void LoadFile(const std::wstring& file, std::size_t& loaded);
    bool HasExplicitTarget() const;

    ToolRegistry                            m_registry;
    std::unique_ptr<ToolLoader>             m_loader;
    LogFn                                   m_log;
    std::wstring                            m_exeDir;
    std::wstring                            m_override;
    bool                                    m_running = false;
};

} // namespace toolbox
} // namespace arecord
