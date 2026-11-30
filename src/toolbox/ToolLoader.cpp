// ============================================================
// AirUI - ToolLoader.cpp (Windows)
// 工具插件加载与实例生命周期。
//
// 这里刻意保留"软卸载"：DestroyAll 只 destroy 实例，不 FreeLibrary。
// 旧实例的 vtable / 静态对象仍在模块里，物理卸载要等 v2.0 的引用计数
// 与 quiesce（见 docs/toolbox-plugin-plan.md §3.6）。
// ============================================================
#include "toolbox/ToolLoader.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <utility>

namespace arecord {
namespace toolbox {

namespace {

struct ToolApi
{
    AiruiToolAbiFn      abi      = nullptr;
    AiruiToolManifestFn manifest = nullptr;
    AiruiToolCreateFn   create   = nullptr;
    AiruiToolDestroyFn  destroy  = nullptr;
    AiruiToolEventFn    onEvent  = nullptr;
};

template <typename Fn>
Fn Resolve(HMODULE module, const char* name)
{
    return reinterpret_cast<Fn>(GetProcAddress(module, name));
}

std::string Utf8FromWide(const std::wstring& wide)
{
    if (wide.empty()) return std::string();
    const int need = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(),
                                         static_cast<int>(wide.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (need <= 0) return std::string();
    std::string out(static_cast<size_t>(need), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()),
                        &out[0], need, nullptr, nullptr);
    return out;
}

// 失败条目在 manifest 还没读出来时也要有 id，用文件名主干顶上。
std::string StemOf(const std::wstring& path)
{
    std::wstring stem = path;
    const std::wstring::size_type slash = stem.find_last_of(L"\\/");
    if (slash != std::wstring::npos) stem.erase(0, slash + 1);
    const std::wstring::size_type dot = stem.find_last_of(L'.');
    if (dot != std::wstring::npos) stem.erase(dot);
    return Utf8FromWide(stem);
}

// 读 PE 头里的 Machine 字段而不执行 DLL：位数不符要给可读原因，
// 不能等 LoadLibraryW 报一个 193 了事（计划书 §3.7）。
bool ReadPeMachine(const std::wstring& path, uint16_t& machine, std::string& error)
{
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file) {
        error = "无法打开插件文件";
        return false;
    }

    unsigned char dos[0x40] = {0};
    file.read(reinterpret_cast<char*>(dos), sizeof(dos));
    if (file.gcount() < static_cast<std::streamsize>(sizeof(dos)) ||
        dos[0] != 'M' || dos[1] != 'Z') {
        error = "不是有效的 PE 文件";
        return false;
    }

    const uint32_t peOffset = static_cast<uint32_t>(dos[0x3C])
                            | (static_cast<uint32_t>(dos[0x3D]) << 8)
                            | (static_cast<uint32_t>(dos[0x3E]) << 16)
                            | (static_cast<uint32_t>(dos[0x3F]) << 24);

    file.seekg(static_cast<std::streamoff>(peOffset), std::ios::beg);
    unsigned char pe[6] = {0};
    file.read(reinterpret_cast<char*>(pe), sizeof(pe));
    if (file.gcount() < static_cast<std::streamsize>(sizeof(pe)) ||
        pe[0] != 'P' || pe[1] != 'E' || pe[2] != 0 || pe[3] != 0) {
        error = "不是有效的 PE 文件";
        return false;
    }

    machine = static_cast<uint16_t>(pe[4] | (pe[5] << 8));
    return true;
}

uint16_t HostMachine()
{
#ifdef _WIN64
    return 0x8664;   // IMAGE_FILE_MACHINE_AMD64
#else
    return 0x014c;   // IMAGE_FILE_MACHINE_I386
#endif
}

std::string CapNames(uint32_t bits)
{
    struct NameBit { uint32_t bit; const char* name; };
    static const NameBit kNames[] = {
        { AIRUI_TOOL_CAP_LOG,            "log" },
        { AIRUI_TOOL_CAP_ALLOC,          "alloc" },
        { AIRUI_TOOL_CAP_IPC,            "ipc" },
        { AIRUI_TOOL_CAP_TOAST,          "toast" },
        { AIRUI_TOOL_CAP_TIMER,          "timer" },
        { AIRUI_TOOL_CAP_CONFIG,         "config" },
        { AIRUI_TOOL_CAP_INVALIDATE,     "invalidate" },
        { AIRUI_TOOL_CAP_NOTIFY_REFRESH, "notify_refresh" },
        { AIRUI_TOOL_CAP_PEER,           "peer" },
        { AIRUI_TOOL_CAP_DB,             "db" },
    };

    std::string out;
    for (const NameBit& entry : kNames) {
        if ((bits & entry.bit) == 0) continue;
        if (!out.empty()) out += ", ";
        out += entry.name;
    }
    return out;
}

std::string Numbered(const char* fmt, unsigned a, unsigned b)
{
    char buf[192] = {0};
    std::snprintf(buf, sizeof(buf), fmt, a, b);
    return std::string(buf);
}

} // namespace

ToolLoader::ToolLoader(ToolRegistry& registry)
    : m_registry(registry)
{
    m_uiCaps = AIRUI_TOOL_CAP_LOG | AIRUI_TOOL_CAP_ALLOC | AIRUI_TOOL_CAP_IPC
             | AIRUI_TOOL_CAP_TOAST | AIRUI_TOOL_CAP_TIMER | AIRUI_TOOL_CAP_CONFIG
             | AIRUI_TOOL_CAP_INVALIDATE | AIRUI_TOOL_CAP_NOTIFY_REFRESH
             | AIRUI_TOOL_CAP_PEER;
    m_serviceCaps = AIRUI_TOOL_CAP_LOG | AIRUI_TOOL_CAP_ALLOC | AIRUI_TOOL_CAP_DB
                  | AIRUI_TOOL_CAP_NOTIFY_REFRESH | AIRUI_TOOL_CAP_PEER;
}

ToolLoader::~ToolLoader()
{
    DestroyAll();
}

void ToolLoader::SetHost(const AiruiHostApi& host)
{
    m_hostProto = host;
}

void ToolLoader::SetCaps(uint32_t uiCaps, uint32_t serviceCaps)
{
    m_uiCaps      = uiCaps;
    m_serviceCaps = serviceCaps;
}

void ToolLoader::SetLoadHook(std::function<void(const std::wstring&)> hook)
{
    m_loadHook = std::move(hook);
}

ToolLoader::LoadedModule* ToolLoader::Find(const std::string& id, AiruiContext context)
{
    for (const std::unique_ptr<LoadedModule>& module : m_modules) {
        if (module->id == id && module->context == context) return module.get();
    }
    return nullptr;
}

const ToolLoader::LoadedModule* ToolLoader::Find(const std::string& id, AiruiContext context) const
{
    for (const std::unique_ptr<LoadedModule>& module : m_modules) {
        if (module->id == id && module->context == context) return module.get();
    }
    return nullptr;
}

void ToolLoader::RecordFailure(const std::string& id, AiruiContext context,
                               const std::wstring& path, const std::string& error)
{
    ToolEntry entry;
    entry.id         = id;
    entry.path       = Utf8FromWide(path);
    entry.context    = context;
    entry.available  = false;
    entry.lastError  = error;
    m_registry.Register(std::move(entry));
}

bool ToolLoader::Load(const std::wstring& dllPath, AiruiContext context, std::string& error)
{
    error.clear();

    if (context != AIRUI_CTX_UI && context != AIRUI_CTX_SERVICE) {
        error = "未知加载上下文";
        RecordFailure(StemOf(dllPath), context, dllPath, error);
        return false;
    }

    uint16_t machine = 0;
    if (!ReadPeMachine(dllPath, machine, error)) {
        RecordFailure(StemOf(dllPath), context, dllPath, error);
        return false;
    }

    if (machine != HostMachine()) {
        error = Numbered("架构不匹配（插件 0x%04X，宿主 0x%04X）", machine, HostMachine());
        RecordFailure(StemOf(dllPath), context, dllPath, error);
        return false;
    }

    // 上下文过滤发生在这里之前是不可能的：manifest 在 DLL 里。这条钩子
    // 让测试能证明"位数/ABI 之类的前置失败根本没有 LoadLibraryW"。
    if (m_loadHook) m_loadHook(dllPath);

    HMODULE module = LoadLibraryW(dllPath.c_str());
    if (!module) {
        error = Numbered("LoadLibraryW 失败（err=%u）",
                         static_cast<unsigned>(GetLastError()), 0);
        RecordFailure(StemOf(dllPath), context, dllPath, error);
        return false;
    }

    ToolApi api;
    api.abi      = Resolve<AiruiToolAbiFn>(module, AIRUI_TOOL_FN_ABI);
    api.manifest = Resolve<AiruiToolManifestFn>(module, AIRUI_TOOL_FN_MANIFEST);
    api.create   = Resolve<AiruiToolCreateFn>(module, AIRUI_TOOL_FN_CREATE);
    api.destroy  = Resolve<AiruiToolDestroyFn>(module, AIRUI_TOOL_FN_DESTROY);
    api.onEvent  = Resolve<AiruiToolEventFn>(module, AIRUI_TOOL_FN_EVENT);

    const char* missing = nullptr;
    if (!api.abi)      missing = AIRUI_TOOL_FN_ABI;
    else if (!api.manifest) missing = AIRUI_TOOL_FN_MANIFEST;
    else if (!api.create)   missing = AIRUI_TOOL_FN_CREATE;
    else if (!api.destroy)  missing = AIRUI_TOOL_FN_DESTROY;
    else if (!api.onEvent)  missing = AIRUI_TOOL_FN_EVENT;

    if (missing) {
        error = std::string("缺少导出符号 ") + missing;
        FreeLibrary(module);
        RecordFailure(StemOf(dllPath), context, dllPath, error);
        return false;
    }

    const uint32_t pluginAbi = api.abi();
    if (pluginAbi != AIRUI_TOOL_ABI) {
        error = Numbered("ABI 不匹配（插件 %u，宿主 %u）", pluginAbi, AIRUI_TOOL_ABI);
        FreeLibrary(module);
        RecordFailure(StemOf(dllPath), context, dllPath, error);
        return false;
    }

    const char* json = api.manifest();
    if (!json || !*json) {
        error = "manifest() 返回空";
        FreeLibrary(module);
        RecordFailure(StemOf(dllPath), context, dllPath, error);
        return false;
    }

    ToolManifest manifest;
    std::string parseError;
    if (!ToolManifest::Parse(json, manifest, parseError)) {
        error = "manifest: " + parseError;
        FreeLibrary(module);
        RecordFailure(StemOf(dllPath), context, dllPath, error);
        return false;
    }

    if (manifest.abi != pluginAbi) {
        error = "manifest 声明的 abi 与 abi() 不一致";
        FreeLibrary(module);
        RecordFailure(manifest.id, context, dllPath, error);
        return false;
    }

    const ToolContextDecl* decl = manifest.FindContext(context);
    if (!decl) {
        error = std::string("未声明 ") + ContextName(context) + " 上下文";
        FreeLibrary(module);
        RecordFailure(manifest.id, context, dllPath, error);
        return false;
    }

    const uint32_t caps    = (context == AIRUI_CTX_UI) ? m_uiCaps : m_serviceCaps;
    const uint32_t missingCaps = decl->requiredCaps & ~caps;
    if (missingCaps != 0) {
        error = "缺少宿主能力: " + CapNames(missingCaps);
        FreeLibrary(module);
        RecordFailure(manifest.id, context, dllPath, error);
        return false;
    }

    if (LoadedModule* existing = Find(manifest.id, context)) {
        // 同一路径重复扫描是常态（两个宿主各扫一次），按成功处理。
        const bool samePath = (existing->path == dllPath);
        FreeLibrary(module);
        if (samePath) return true;
        error = "同 id 已从其它路径加载: " + Utf8FromWide(existing->path);
        RecordFailure(manifest.id, context, dllPath, error);
        return false;
    }

    std::unique_ptr<LoadedModule> loaded = std::make_unique<LoadedModule>();
    loaded->path    = dllPath;
    loaded->id      = manifest.id;
    loaded->context = context;
    loaded->mode    = decl->mode;
    loaded->module  = module;
    loaded->create  = api.create;
    loaded->destroy = api.destroy;
    loaded->onEvent = api.onEvent;

    // 宿主表按上下文补全；插件拿到的指针活到实例销毁（unique_ptr 保证不搬家）。
    loaded->host         = m_hostProto;
    loaded->host.abi     = AIRUI_TOOL_ABI;
    loaded->host.size    = sizeof(AiruiHostApi);
    loaded->host.caps    = caps;
    loaded->host.context = context;

    ToolEntry entry;
    entry.id           = manifest.id;
    entry.name         = manifest.name;
    entry.version      = manifest.version;
    entry.path         = Utf8FromWide(dllPath);
    entry.context      = context;
    entry.declaredMode = decl->mode;
    entry.actualMode   = decl->mode;
    entry.requiredCaps = decl->requiredCaps;
    entry.navGroup     = manifest.navGroup;
    entry.navLabel     = manifest.navLabel;
    entry.navOrder     = manifest.navOrder;
    entry.commands     = manifest.commands;
    entry.available    = true;
    m_registry.Register(entry);

    m_modules.push_back(std::move(loaded));

    if (decl->mode == AIRUI_LOAD_EAGER) {
        // 服务侧采集必须启动即就绪，create 失败等于加载失败。
        std::string createError;
        if (!Instantiate(manifest.id, context, createError)) {
            error = createError;
            return false;
        }
    }

    return true;
}

bool ToolLoader::Instantiate(const std::string& id, AiruiContext context, std::string& error)
{
    error.clear();

    LoadedModule* loaded = Find(id, context);
    if (!loaded) {
        error = "插件未加载: " + id;
        return false;
    }
    if (loaded->instance) return true;
    if (!loaded->create) {
        error = "缺少 create 导出";
        return false;
    }

    void* instance = loaded->create(&loaded->host, context);
    if (!instance) {
        error = "create() 返回空";
        loaded->lastError = error;
        const ToolEntry* current = m_registry.Find(id, context);
        if (current) {
            ToolEntry entry = *current;
            entry.available = false;
            entry.lastError = error;
            m_registry.Register(std::move(entry));
        }
        return false;
    }

    loaded->instance = instance;
    m_registry.Log(std::string("[tool] ctx=") + ContextName(context)
                   + " id=" + id + " created");
    return true;
}

int ToolLoader::Dispatch(const std::string& id, AiruiContext context, const AiruiToolEvent& event)
{
    LoadedModule* loaded = Find(id, context);
    if (!loaded) return AIRUI_TOOL_RESULT_ERROR;

    if (!loaded->instance) {
        std::string why;
        if (!Instantiate(id, context, why)) return AIRUI_TOOL_RESULT_ERROR;
        loaded = Find(id, context);
        if (!loaded || !loaded->instance) return AIRUI_TOOL_RESULT_ERROR;
    }

    AiruiToolEvent copy = event;
    if (copy.size == 0) copy.size = sizeof(AiruiToolEvent);

    const int rc = loaded->onEvent
        ? loaded->onEvent(loaded->instance, context, &copy)
        : AIRUI_TOOL_RESULT_UNHANDLED;
    if (rc < 0) {
        m_registry.Log(std::string("[tool] ctx=") + ContextName(context)
                       + " id=" + id + " event failed: type="
                       + std::to_string(static_cast<unsigned>(copy.type)));
    }
    return rc;
}

bool ToolLoader::IsInstantiated(const std::string& id, AiruiContext context) const
{
    const LoadedModule* loaded = Find(id, context);
    return loaded && loaded->instance != nullptr;
}

void* ToolLoader::Instance(const std::string& id, AiruiContext context) const
{
    const LoadedModule* loaded = Find(id, context);
    return loaded ? loaded->instance : nullptr;
}

void ToolLoader::DestroyAll()
{
    // 逆序销毁，与 PluginManager::DetachAll 的依赖假设一致。
    for (auto it = m_modules.rbegin(); it != m_modules.rend(); ++it) {
        LoadedModule& loaded = **it;
        if (!loaded.instance) continue;
        if (loaded.destroy) loaded.destroy(loaded.instance, loaded.context);
        loaded.instance = nullptr;
        m_registry.Log(std::string("[tool] ctx=") + ContextName(loaded.context)
                       + " id=" + loaded.id + " destroyed");
    }
    // 软卸载：句柄与静态状态保留在模块里，不 FreeLibrary。
    m_modules.clear();
}

} // namespace toolbox
} // namespace arecord
