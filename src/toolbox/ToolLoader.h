#pragma once
// ============================================================
// AirUI - ToolLoader.h (Windows)
//
// 工具插件加载器：把 discover -> validate -> create 这一条链做成
// 唯一实现，前台与后台宿主只传自己的 AiruiContext 与能力位掩码。
//
// 校验顺序（照 docs/toolbox-plugin-plan.md §3.3，任一失败只禁用
// 该上下文，并在注册表里留下可读原因）：
//   PE 位数 -> LoadLibrary -> 5 个导出符号 -> abi() 严格相等
//   -> manifest 解析 -> 声明了本上下文 -> requires ⊆ caps -> create
//
// 句柄一律用 void* 穿过头文件，平台类型只出现在 .cpp，与仓库的
// 平台层剥离约定一致（头文件本身可在白盒测试里直接 include）。
// ============================================================
#include "pluginapi/airui_tool_abi.h"
#include "toolbox/ToolManifest.h"
#include "toolbox/ToolRegistry.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace arecord {
namespace toolbox {

class ToolLoader
{
public:
    explicit ToolLoader(ToolRegistry& registry);
    ~ToolLoader();

    ToolLoader(const ToolLoader&) = delete;
    ToolLoader& operator=(const ToolLoader&) = delete;

    // 宿主能力回调原型。abi / size / caps / context 由加载器按上下文填写，
    // ctx 指针原样传给插件（每个宿主进程只有一个实例，简单且够用）。
    void SetHost(const AiruiHostApi& host);

    // 本宿主实际能提供的 capability 位；缺省按计划书的两套子集。
    void SetCaps(uint32_t uiCaps, uint32_t serviceCaps);

    // 测试接缝：真正 LoadLibraryW 之前回调一次，用来断言"上下文未声明时
    // 根本不加载 DLL"。生产环境不需要设置。
    void SetLoadHook(std::function<void(const std::wstring&)> hook);

    // 扫描结果的装载入口。成功 = 已注册且可用（eager 插件此时已 create）。
    // 失败时 error 是可读中文原因，注册表里同键条目标记为不可用。
    bool Load(const std::wstring& dllPath, AiruiContext context, std::string& error);

    // 按需实例化（lazy / background）。已实例化时直接返回 true。
    bool Instantiate(const std::string& id, AiruiContext context, std::string& error);

    // 事件入口：未实例化时先尝试 Instantiate，再把事件交给插件。
    // 返回插件自己的 AIRUI_TOOL_RESULT_*，未加载/失败返回 ERROR。
    int Dispatch(const std::string& id, AiruiContext context, const AiruiToolEvent& event);

    bool   IsInstantiated(const std::string& id, AiruiContext context) const;
    // 插件私有实例指针（无实例/未加载返回 nullptr）。只为白盒测试与宿主
    // 诊断暴露；生命周期仍由加载器独占，调用方不得保存或释放。
    void*  Instance(const std::string& id, AiruiContext context) const;
    std::size_t LoadedCount() const { return m_modules.size(); }

    // 逆序 destroy 所有实例，但不 FreeLibrary（软卸载，v1.x 契约）。
    // 旧实例的 vtable 仍在模块里，物理卸载留到 v2.0。
    void DestroyAll();

private:
    struct LoadedModule
    {
        std::wstring      path;
        std::string       id;
        AiruiContext      context = AIRUI_CTX_UI;
        AiruiLoadMode     mode    = AIRUI_LOAD_LAZY;
        void*             module  = nullptr;    // HMODULE
        void*             instance = nullptr;
        AiruiToolDestroyFn destroy = nullptr;
        AiruiToolEventFn   onEvent = nullptr;
        AiruiToolCreateFn  create  = nullptr;
        AiruiHostApi       host{};
        std::string        lastError;
    };

    LoadedModule* Find(const std::string& id, AiruiContext context);
    const LoadedModule* Find(const std::string& id, AiruiContext context) const;

    void RecordFailure(const std::string& id, AiruiContext context,
                       const std::wstring& path, const std::string& error);

    ToolRegistry&  m_registry;
    AiruiHostApi   m_hostProto{};
    uint32_t       m_uiCaps      = 0;
    uint32_t       m_serviceCaps = 0;
    // unique_ptr：宿主表指针要交给插件并活到实例销毁，vector 扩容不能搬家。
    std::vector<std::unique_ptr<LoadedModule>> m_modules;
    std::function<void(const std::wstring&)> m_loadHook;
};

} // namespace toolbox
} // namespace arecord
