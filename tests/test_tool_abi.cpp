// ============================================================
// AirUI - tool plugin ABI contract test (Windows)
//
// Drives the real sample DLLs that CMake builds next to this exe:
//   tool-hello.dll   ui / lazy      tool.beacon  service / eager
//   tool-abi2.dll    abi() = 2      (must be rejected)
//   tool-dual.dll    ui lazy + service eager (two independent instances)
//
// 覆盖计划书 §5 v0.9 的验收项：
//   * 裸 LoadLibrary + 5 个导出符号 + 跨模块 create/event/destroy
//   * 注册表按 (id, context) 记录，lazy 不提前 create，Dispatch 才实例化
//   * 未声明上下文 / ABI 不符 / 位数不符 / 缺能力 都被拒且原因可读
//   * 位数与 ABI 校验发生在 LoadLibraryW 之前（load hook 计数）
//   * 同路径重复扫描是幂等的
// ============================================================
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "pluginapi/airui_tool_abi.h"
#include "toolbox/ToolLoader.h"
#include "toolbox/ToolManifest.h"
#include "toolbox/ToolRegistry.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace arecord::toolbox;

namespace {

int g_failures = 0;

void Check(bool ok, const char* what)
{
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++g_failures;
    } else {
        std::printf("PASS: %s\n", what);
    }
}

bool Contains(const std::string& text, const char* needle)
{
    return text.find(needle) != std::string::npos;
}

std::wstring ExeDir()
{
    wchar_t buffer[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    std::wstring path(buffer);
    const std::wstring::size_type slash = path.find_last_of(L'\\');
    if (slash == std::wstring::npos) return std::wstring();
    return path.substr(0, slash + 1);
}

std::wstring Plugin(const wchar_t* name)
{
    return ExeDir() + name;
}

// 宿主侧记录：插件每次 log / alloc / free 都会落到这里，测试据此断言
// "事件真的进了 DLL"和"内存确实走了宿主分配器"。
struct Recorder
{
    std::vector<std::string> lines;
    int allocs = 0;
    int frees = 0;
};

Recorder* AsRecorder(void* ctx) { return static_cast<Recorder*>(ctx); }

void AIRUI_TOOL_CALL HostLog(void* ctx, int level, const char* utf8)
{
    (void)level;
    if (Recorder* rec = AsRecorder(ctx)) rec->lines.push_back(utf8 ? utf8 : "");
}

void* AIRUI_TOOL_CALL HostAlloc(void* ctx, size_t bytes)
{
    if (Recorder* rec = AsRecorder(ctx)) ++rec->allocs;
    return std::malloc(bytes ? bytes : 1);
}

void AIRUI_TOOL_CALL HostFree(void* ctx, void* block)
{
    if (Recorder* rec = AsRecorder(ctx)) ++rec->frees;
    std::free(block);
}

AiruiHostApi MakeHost(Recorder* rec)
{
    AiruiHostApi host{};
    host.ctx   = rec;
    host.log   = &HostLog;
    host.alloc = &HostAlloc;
    host.free  = &HostFree;
    return host;
}

bool HasLine(const Recorder& rec, const char* needle)
{
    for (const std::string& line : rec.lines) {
        if (line.find(needle) != std::string::npos) return true;
    }
    return false;
}

int CountLines(const Recorder& rec, const char* needle)
{
    int count = 0;
    for (const std::string& line : rec.lines) {
        if (line.find(needle) != std::string::npos) ++count;
    }
    return count;
}

AiruiToolEvent Event(uint32_t type, const char* key = nullptr,
                     const char* payload = nullptr)
{
    AiruiToolEvent event{};
    event.size = sizeof(AiruiToolEvent);
    event.type = type;
    event.key = key;
    event.payload_utf8 = payload;
    return event;
}

bool WriteFakePe(const std::wstring& path, uint16_t machine)
{
    std::vector<unsigned char> bytes(0x48, 0);
    bytes[0] = 'M';
    bytes[1] = 'Z';
    bytes[0x3C] = 0x40;                 // e_lfanew
    bytes[0x40] = 'P';
    bytes[0x41] = 'E';
    bytes[0x44] = static_cast<unsigned char>(machine & 0xFF);
    bytes[0x45] = static_cast<unsigned char>((machine >> 8) & 0xFF);

    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = WriteFile(file, bytes.data(),
                              static_cast<DWORD>(bytes.size()), &written, nullptr);
    CloseHandle(file);
    return ok && written == bytes.size();
}

} // namespace

int main()
{
    // ---- 1. 裸 ABI：符号齐全、清单可解析、跨模块 create/event/destroy ----
    {
        HMODULE dll = LoadLibraryW(Plugin(L"tool-hello.dll").c_str());
        Check(dll != nullptr, "tool-hello.dll loads");
        if (!dll) {
            std::printf("FAILED: sample DLL missing next to the test exe\n");
            return 1;
        }

        auto abi      = reinterpret_cast<AiruiToolAbiFn>(GetProcAddress(dll, AIRUI_TOOL_FN_ABI));
        auto manifestFn = reinterpret_cast<AiruiToolManifestFn>(GetProcAddress(dll, AIRUI_TOOL_FN_MANIFEST));
        auto create   = reinterpret_cast<AiruiToolCreateFn>(GetProcAddress(dll, AIRUI_TOOL_FN_CREATE));
        auto destroy  = reinterpret_cast<AiruiToolDestroyFn>(GetProcAddress(dll, AIRUI_TOOL_FN_DESTROY));
        auto onEvent  = reinterpret_cast<AiruiToolEventFn>(GetProcAddress(dll, AIRUI_TOOL_FN_EVENT));

        Check(abi && manifestFn && create && destroy && onEvent,
              "all five exported symbols resolve");
        Check(abi && abi() == AIRUI_TOOL_ABI, "abi() equals AIRUI_TOOL_ABI");

        ToolManifest manifest;
        std::string error;
        Check(manifestFn &&
              ToolManifest::Parse(manifestFn(), manifest, error),
              "manifest() parses");
        Check(manifest.id == "tool.hello", "manifest id");
        Check(manifest.HasContext(AIRUI_CTX_UI), "manifest declares ui");
        Check(!manifest.HasContext(AIRUI_CTX_SERVICE), "manifest does not declare service");

        Recorder rec;
        AiruiHostApi host = MakeHost(&rec);
        host.abi     = AIRUI_TOOL_ABI;
        host.size    = sizeof(AiruiHostApi);
        host.context = AIRUI_CTX_UI;

        void* instance = create ? create(&host, AIRUI_CTX_UI) : nullptr;
        Check(instance != nullptr, "create() returns an instance");

        const int show = onEvent ? onEvent(instance, AIRUI_CTX_UI, &Event(AIRUI_TOOL_EVT_SHOW))
                                 : AIRUI_TOOL_RESULT_ERROR;
        Check(show == AIRUI_TOOL_RESULT_OK, "on_event(SHOW) is accepted");

        const AiruiToolEvent ping = Event(AIRUI_TOOL_EVT_COMMAND, "hello_ping");
        Check(onEvent && onEvent(instance, AIRUI_CTX_UI, &ping) == AIRUI_TOOL_RESULT_OK,
              "own command is handled");
        const AiruiToolEvent other = Event(AIRUI_TOOL_EVT_COMMAND, "not_mine");
        Check(onEvent && onEvent(instance, AIRUI_CTX_UI, &other) == AIRUI_TOOL_RESULT_UNHANDLED,
              "foreign command is unhandled");

        if (destroy) destroy(instance, AIRUI_CTX_UI);

        Check(HasLine(rec, "tool.hello create"), "plugin logged create");
        Check(HasLine(rec, "event type=1"), "plugin received the show event");
        Check(HasLine(rec, "event type=3"), "plugin received the command event");
        Check(HasLine(rec, "tool.hello destroy"), "plugin logged destroy");
        Check(rec.allocs == 1 && rec.frees == 1,
              "instance memory goes through the host allocator");

        FreeLibrary(dll);
    }

    // ---- 2. Loader + 注册表：lazy 不提前 create，Dispatch 才实例化 ----
    {
        ToolRegistry registry;
        std::vector<std::string> registryLog;
        registry.SetLog([&registryLog](const std::string& line) { registryLog.push_back(line); });

        Recorder rec;
        ToolLoader loader(registry);
        loader.SetHost(MakeHost(&rec));

        std::string error;
        Check(loader.Load(Plugin(L"tool-hello.dll"), AIRUI_CTX_UI, error),
              "loader loads the ui-only plugin");
        if (!error.empty()) std::printf("  error: %s\n", error.c_str());

        const ToolEntry* entry = registry.Find("tool.hello", AIRUI_CTX_UI);
        Check(entry && entry->available, "registry entry is available");
        Check(entry && entry->declaredMode == AIRUI_LOAD_LAZY, "declared lazy is kept");
        Check(entry && entry->actualMode == AIRUI_LOAD_LAZY, "actual lazy is recorded");
        Check(entry && entry->requiredCaps == (AIRUI_TOOL_CAP_LOG | AIRUI_TOOL_CAP_TOAST),
              "requires is translated to capability bits");
        Check(registry.Available("tool.hello", AIRUI_CTX_UI), "Available(id, ctx)");

        Check(!loader.IsInstantiated("tool.hello", AIRUI_CTX_UI),
              "lazy plugin is not created during Load");
        Check(rec.allocs == 0, "no plugin allocation before the first event");

        const int rc = loader.Dispatch("tool.hello", AIRUI_CTX_UI,
                                       Event(AIRUI_TOOL_EVT_SHOW));
        Check(rc == AIRUI_TOOL_RESULT_OK, "Dispatch auto-instantiates and delivers");
        Check(loader.IsInstantiated("tool.hello", AIRUI_CTX_UI),
              "Dispatch left the instance alive");
        Check(HasLine(rec, "tool.hello create"), "create happened on first Dispatch");
        Check(rec.allocs == 1, "instance allocated once");

        // 同一个实例复用，不会每次事件都 create。
        loader.Dispatch("tool.hello", AIRUI_CTX_UI, Event(AIRUI_TOOL_EVT_REFRESH));
        Check(rec.allocs == 1, "later events reuse the instance");

        loader.DestroyAll();
        Check(!loader.IsInstantiated("tool.hello", AIRUI_CTX_UI), "DestroyAll drops the instance");
        Check(rec.frees == 1, "destroy returns the memory to the host");
        Check(loader.LoadedCount() == 0, "soft unload clears the module table");

        Check(!registryLog.empty(), "registry logged the discovery result");
        Check(registryLog[0].rfind("[tool] ctx=ui", 0) == 0,
              "log line starts with [tool] ctx=");
    }

    // ---- 3. 上下文过滤：ui-only 插件不加载到 service 上下文 ----
    {
        ToolRegistry registry;
        Recorder rec;
        ToolLoader loader(registry);
        loader.SetHost(MakeHost(&rec));

        int loads = 0;
        loader.SetLoadHook([&loads](const std::wstring&) { ++loads; });

        std::string error;
        Check(!loader.Load(Plugin(L"tool-hello.dll"), AIRUI_CTX_SERVICE, error),
              "ui-only plugin is rejected in the service context");
        Check(Contains(error, "service"), "reason names the missing context");
        Check(!registry.Available("tool.hello", AIRUI_CTX_SERVICE),
              "rejected context stays unavailable");
        Check(registry.LastError("tool.hello", AIRUI_CTX_SERVICE) == error,
              "registry keeps the reason");
        Check(loads == 1, "context filtering needs the manifest, so the DLL was inspected");
        Check(loader.LoadedCount() == 0, "no module registered for the rejected context");
    }

    // ---- 4. ABI 不符：tool-abi2.dll 必须被拒 ----
    {
        ToolRegistry registry;
        Recorder rec;
        ToolLoader loader(registry);
        loader.SetHost(MakeHost(&rec));

        std::string error;
        Check(!loader.Load(Plugin(L"tool-abi2.dll"), AIRUI_CTX_UI, error),
              "abi() = 2 plugin is rejected");
        Check(Contains(error, "ABI"), "reason mentions ABI");
        Check(!registry.Available("tool-abi2", AIRUI_CTX_UI),
              "abi2 entry is unavailable (recorded under the file stem)");
        Check(Contains(registry.LastError("tool-abi2", AIRUI_CTX_UI), "ABI"),
              "abi2 rejection reason mentions ABI");
        Check(loader.LoadedCount() == 0, "abi2 contributed no module");
    }

    // ---- 5. 位数预检：读 PE 头，LoadLibrary 之前就拒绝 ----
    {
        const std::wstring fake = ExeDir() + L"tool-arch-probe.dll";
        Check(WriteFakePe(fake, 0x1234), "fake PE file written");

        ToolRegistry registry;
        Recorder rec;
        ToolLoader loader(registry);
        loader.SetHost(MakeHost(&rec));

        int loads = 0;
        loader.SetLoadHook([&loads](const std::wstring&) { ++loads; });

        std::string error;
        Check(!loader.Load(fake, AIRUI_CTX_UI, error), "wrong-architecture file is rejected");
        Check(Contains(error, "架构"), "reason mentions architecture");
        Check(loads == 0, "PE check rejected the file before LoadLibraryW");
        Check(loader.LoadedCount() == 0, "no module for the fake file");

        DeleteFileW(fake.c_str());
    }

    // ---- 6. 缺能力：宿主声明不了 toast 就不要加载要 toast 的插件 ----
    {
        ToolRegistry registry;
        Recorder rec;
        ToolLoader loader(registry);
        loader.SetHost(MakeHost(&rec));
        loader.SetCaps(AIRUI_TOOL_CAP_LOG | AIRUI_TOOL_CAP_ALLOC, 0u);

        std::string error;
        Check(!loader.Load(Plugin(L"tool-hello.dll"), AIRUI_CTX_UI, error),
              "plugin requiring a missing capability is rejected");
        Check(Contains(error, "能力"), "reason mentions capability");
        Check(Contains(error, "toast"), "reason names the missing capability");
        Check(loader.LoadedCount() == 0, "missing capability contributed no module");
    }

    // ---- 7. service eager：Load 即 create，且不接受 ui 上下文 ----
    {
        ToolRegistry registry;
        Recorder rec;
        ToolLoader loader(registry);
        loader.SetHost(MakeHost(&rec));

        std::string error;
        Check(loader.Load(Plugin(L"tool-beacon.dll"), AIRUI_CTX_SERVICE, error),
              "service-only plugin loads in the service context");
        Check(rec.allocs == 1, "eager plugin is created during Load");
        Check(loader.IsInstantiated("tool.beacon", AIRUI_CTX_SERVICE),
              "eager instance is alive after Load");

        const ToolEntry* entry = registry.Find("tool.beacon", AIRUI_CTX_SERVICE);
        Check(entry && entry->actualMode == AIRUI_LOAD_EAGER, "eager mode recorded");

        std::string uiError;
        Check(!loader.Load(Plugin(L"tool-beacon.dll"), AIRUI_CTX_UI, uiError),
              "service-only plugin is rejected in the ui context");
        Check(Contains(uiError, "ui"), "reason names the missing ui context");

        loader.DestroyAll();
        Check(rec.frees == 1, "eager instance destroyed by DestroyAll");
    }

    // ---- 8. 文件不存在：可读原因而不是崩溃 ----
    {
        ToolRegistry registry;
        Recorder rec;
        ToolLoader loader(registry);
        loader.SetHost(MakeHost(&rec));

        std::string error;
        Check(!loader.Load(L"tool-does-not-exist.dll", AIRUI_CTX_UI, error),
              "missing plugin file is rejected");
        Check(Contains(error, "无法打开"), "reason explains the missing file");
        Check(loader.LoadedCount() == 0, "nothing loaded for a missing file");
    }

    // ---- 9. 同路径重复扫描是幂等的 ----
    {
        ToolRegistry registry;
        Recorder rec;
        ToolLoader loader(registry);
        loader.SetHost(MakeHost(&rec));

        std::string error;
        Check(loader.Load(Plugin(L"tool-hello.dll"), AIRUI_CTX_UI, error),
              "first scan loads the plugin");
        std::string again;
        Check(loader.Load(Plugin(L"tool-hello.dll"), AIRUI_CTX_UI, again),
              "second scan of the same path succeeds");
        Check(registry.Count() == 1, "second scan does not duplicate the registry entry");
        Check(loader.LoadedCount() == 1, "second scan does not duplicate the module");
    }

    // ---- 10. 双上下文：同一 DLL 两个实例互不串用 ----
    {
        ToolRegistry registry;
        Recorder rec;
        ToolLoader loader(registry);
        loader.SetHost(MakeHost(&rec));

        std::string error;
        Check(loader.Load(Plugin(L"tool-dual.dll"), AIRUI_CTX_UI, error),
              "dual plugin loads in the ui context");
        Check(loader.Load(Plugin(L"tool-dual.dll"), AIRUI_CTX_SERVICE, error),
              "dual plugin loads in the service context");
        Check(registry.Available("tool.dual", AIRUI_CTX_UI), "ui entry is available");
        Check(registry.Available("tool.dual", AIRUI_CTX_SERVICE),
              "service entry is available");
        Check(!loader.IsInstantiated("tool.dual", AIRUI_CTX_UI), "ui stays lazy");
        Check(loader.IsInstantiated("tool.dual", AIRUI_CTX_SERVICE),
              "service is eager");

        std::string uiError;
        Check(loader.Instantiate("tool.dual", AIRUI_CTX_UI, uiError),
              "ui instance instantiates on demand");
        void* ui  = loader.Instance("tool.dual", AIRUI_CTX_UI);
        void* svc = loader.Instance("tool.dual", AIRUI_CTX_SERVICE);
        Check(ui != nullptr && svc != nullptr && ui != svc,
              "two contexts get distinct instances");

        loader.Dispatch("tool.dual", AIRUI_CTX_UI, Event(AIRUI_TOOL_EVT_SHOW));
        loader.Dispatch("tool.dual", AIRUI_CTX_SERVICE, Event(AIRUI_TOOL_EVT_SHOW));

        loader.DestroyAll();
        Check(rec.frees == 2, "DestroyAll releases both instances");
        Check(loader.Instance("tool.dual", AIRUI_CTX_UI) == nullptr &&
              loader.Instance("tool.dual", AIRUI_CTX_SERVICE) == nullptr,
              "both handles are cleared");
        Check(CountLines(rec, "tool.dual create") == 2,
              "each context logged its own create");
        Check(CountLines(rec, "tool.dual destroy") == 2,
              "each context logged its own destroy");
    }

    if (g_failures == 0) {
        std::printf("PASS\n");
        return 0;
    }
    std::printf("FAILED: %d check(s)\n", g_failures);
    return 1;
}
