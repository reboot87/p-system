// ============================================================
// AirUI - collector plugin host test (Windows)
//
// 验证 airecordd 启动时挂载的 CollectorPluginHost（服务端）与前台
// ui 上下文共用 PluginHost 的过滤规则：
//   * 默认扫描 <exe>\plugins，只装载声明本上下文的插件
//   * 一层子目录也扫；ui-only / abi2 被拒且原因留在注册表
//   * AIRUI_TOOL_DLL 支持目录与单个 DLL，显式 SetDirectory 优先
//   * 默认目录缺失时零日志零装载（宿主行为不变）
//   * eager 插件启动即 create，Stop() 逆序 destroy
//   * ui 宿主把可用工具投影成导航项（ToolCatalog）
//
// 样例 DLL 从当前测试 exe 目录复制到临时目录，绝不污染构建输出。
// ============================================================
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "pluginapi/airui_tool_abi.h"
#include "toolbox/CollectorPluginHost.h"
#include "toolbox/ToolCatalog.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

using namespace arecord::toolbox;

namespace {

namespace fs = std::filesystem;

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

std::wstring TempRoot()
{
    wchar_t buffer[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, buffer);
    return std::wstring(buffer) + L"airui_collector_host_"
         + std::to_wstring(GetCurrentProcessId());
}

// 把样例 DLL 放到临时布局里；任何一步失败都直接退出，避免后面的断言
// 变成"文件不存在"的误导性失败。
bool CopySample(const std::wstring& dir, const wchar_t* name)
{
    std::error_code ec;
    fs::create_directories(fs::path(dir), ec);
    if (ec) return false;
    fs::copy_file(fs::path(ExeDir()) / name, fs::path(dir) / name,
                  fs::copy_options::overwrite_existing, ec);
    return !ec;
}

void SetEnvOverride(const wchar_t* value)
{
    SetEnvironmentVariableW(L"AIRUI_TOOL_DLL", value);
}

bool HasLine(const std::vector<std::string>& lines, const char* needle)
{
    for (const std::string& line : lines) {
        if (line.find(needle) != std::string::npos) return true;
    }
    return false;
}

} // namespace

int main()
{
    SetEnvOverride(nullptr);

    const std::wstring root = TempRoot();
    std::error_code ec;
    fs::remove_all(fs::path(root), ec);

    std::wstring pluginDir = root + L"\\plugins";
    std::wstring treeDir   = root + L"\\tree";
    std::wstring onlyDir   = root + L"\\only-ui";
    std::wstring singleDir = root + L"\\single";
    std::wstring emptyRoot = root + L"\\no-plugins";

    Check(CopySample(pluginDir, L"tool-hello.dll") &&
          CopySample(pluginDir, L"tool-beacon.dll") &&
          CopySample(pluginDir, L"tool-abi2.dll"),
          "sample DLLs copied into the default layout");
    Check(CopySample(treeDir, L"tool-beacon.dll") &&
          CopySample(treeDir + L"\\sub", L"tool-dual.dll"),
          "sample DLLs copied into a nested layout");
    Check(CopySample(onlyDir, L"tool-hello.dll"), "ui-only layout prepared");
    Check(CopySample(singleDir, L"tool-beacon.dll"), "single-file layout prepared");
    fs::create_directories(fs::path(emptyRoot), ec);

    // ---- 1. 默认目录：只装载 service，eager 立刻 create ----
    {
        std::vector<std::string> lines;
        CollectorPluginHost host;
        host.SetExeDir(root);
        host.SetLog([&lines](const std::string& line) { lines.push_back(line); });

        Check(host.Target() == fs::path(pluginDir).lexically_normal().wstring(),
              "default target is <exe dir>\\plugins");
        Check(host.Start() == 1, "only the service plugin is loaded");
        Check(host.Running(), "host reports running");
        Check(host.LoadedCount() == 1, "one module is registered");
        Check(host.Registry().Available("tool.beacon", AIRUI_CTX_SERVICE),
              "beacon is available in the service context");
        Check(host.IsInstantiated("tool.beacon", AIRUI_CTX_SERVICE),
              "eager service plugin is created during Start");
        Check(HasLine(lines, "tool.beacon create"), "plugin log reaches the host sink");

        const ToolEntry* hello = host.Registry().Find("tool.hello", AIRUI_CTX_SERVICE);
        Check(hello && !hello->available, "ui-only plugin is rejected");
        Check(hello && Contains(hello->lastError, "service"),
              "rejection reason names the missing context");

        // ABI 校验发生在 manifest 解析之前，所以注册表键退化为文件名主干。
        const ToolEntry* abi2 = host.Registry().Find("tool-abi2", AIRUI_CTX_SERVICE);
        Check(abi2 && !abi2->available, "abi2 plugin is rejected");
        Check(abi2 && Contains(abi2->lastError, "ABI"), "rejection reason mentions ABI");
        Check(HasLine(lines, "reject tool-abi2.dll"), "rejection is logged once");

        Check(host.Start() == 0, "Start while running is a no-op");
        host.Stop();
        Check(!host.Running() && host.LoadedCount() == 0, "Stop unloads the module table");
        Check(HasLine(lines, "tool.beacon destroy"), "Stop destroys the eager instance");
    }

    // ---- 2. 一层子目录也扫描：beacon + dual ----
    {
        std::vector<std::string> lines;
        CollectorPluginHost host;
        host.SetExeDir(root);
        host.SetDirectory(treeDir);
        host.SetLog([&lines](const std::string& line) { lines.push_back(line); });

        Check(host.Start() == 2, "nested directory scan loads beacon and dual");
        Check(host.Registry().Available("tool.dual", AIRUI_CTX_SERVICE),
              "dual plugin's service context is available");
        Check(host.IsInstantiated("tool.dual", AIRUI_CTX_SERVICE),
              "dual plugin is eagerly created");
        Check(!host.Registry().Available("tool.dual", AIRUI_CTX_UI),
              "the ui context is not registered by the service host");
        host.Stop();
        Check(HasLine(lines, "tool.dual destroy"), "dual instance destroyed on Stop");
    }

    // ---- 3. AIRUI_TOOL_DLL：目录与单文件都支持 ----
    {
        SetEnvOverride(onlyDir.c_str());
        CollectorPluginHost host;
        host.SetExeDir(root);
        Check(host.Target() == fs::path(onlyDir).lexically_normal().wstring(),
              "environment variable overrides the default directory");
        Check(host.Start() == 0, "a directory without service plugins loads nothing");
        Check(!host.Registry().Available("tool.hello", AIRUI_CTX_SERVICE),
              "the ui-only plugin stays unavailable");
        host.Stop();

        SetEnvOverride((singleDir + L"\\tool-beacon.dll").c_str());
        Check(host.Start() == 1, "a single DLL path is accepted");
        Check(host.IsInstantiated("tool.beacon", AIRUI_CTX_SERVICE),
              "single-file load also creates the eager instance");
        host.Stop();
    }

    // ---- 4. SetDirectory 优先于环境变量 ----
    {
        SetEnvOverride((root + L"\\does-not-exist").c_str());
        CollectorPluginHost host;
        host.SetExeDir(root);
        host.SetDirectory(pluginDir);
        Check(host.Start() == 1, "explicit directory wins over AIRUI_TOOL_DLL");
        host.Stop();
    }

    // ---- 5. 默认目录缺失：零日志、零装载 ----
    {
        SetEnvOverride(nullptr);
        std::vector<std::string> lines;
        CollectorPluginHost host;
        host.SetExeDir(emptyRoot);
        host.SetLog([&lines](const std::string& line) { lines.push_back(line); });

        Check(host.Start() == 0, "missing default directory loads nothing");
        Check(lines.empty(), "missing default directory logs nothing");
        Check(host.LoadedCount() == 0, "no module for a missing directory");
        host.Stop();
        host.Stop();   // 幂等
        Check(!host.Running(), "double Stop is harmless");
    }

    // ---- 6. 显式路径写错：给出可读提示 ----
    {
        std::vector<std::string> lines;
        CollectorPluginHost host;
        host.SetExeDir(root);
        host.SetDirectory(root + L"\\does-not-exist");
        host.SetLog([&lines](const std::string& line) { lines.push_back(line); });

        Check(host.Start() == 0, "missing explicit directory loads nothing");
        Check(HasLine(lines, "not found"), "explicit missing path is reported");
    }

    // ---- 7. 前台宿主：只装载 ui 上下文，并投影成导航项 ----
    {
        SetEnvOverride(nullptr);
        std::vector<std::string> lines;
        PluginHost host(AIRUI_CTX_UI);
        host.SetExeDir(root);
        host.SetDirectory(treeDir);   // beacon(service only) + sub/dual(ui+service)
        host.SetLog([&lines](const std::string& line) { lines.push_back(line); });
        host.SetToast([](const std::string&, const std::string&, int) {});

        Check(host.Context() == AIRUI_CTX_UI, "host keeps the ui context");
        Check(host.Start() == 1, "ui host loads only the ui-context plugin");
        Check(host.Registry().Available("tool.dual", AIRUI_CTX_UI),
              "dual plugin's ui context is available");
        Check(!host.IsInstantiated("tool.dual", AIRUI_CTX_UI),
              "lazy ui plugin is not created during Start");

        const ToolEntry* beacon = host.Registry().Find("tool.beacon", AIRUI_CTX_UI);
        Check(beacon && !beacon->available, "service-only plugin is rejected in the ui host");
        Check(beacon && Contains(beacon->lastError, "ui"),
              "ui rejection reason names the missing context");

        ToolCatalog catalog(host.Registry());
        Check(catalog.Groups().size() == 1, "one manifest nav group projects into the catalog");
        if (catalog.Groups().size() == 1) {
            const ToolNavGroup& group = catalog.Groups()[0];
            Check(group.title == "Tools", "nav group title comes from the manifest");
            Check(group.items.size() == 1, "only the ui-context plugin becomes a nav item");
            if (group.items.size() == 1) {
                const ToolDescriptor& item = group.items[0];
                Check(item.id == "tool.dual", "nav item id is the manifest id");
                Check(item.label == "Hello", "nav item label comes from nav.label");
                Check(item.mode == AIRUI_LOAD_LAZY, "nav item keeps the declared load mode");
                Check(item.commands.size() == 1 && item.commands[0] == "hello_ping",
                      "nav item carries the declared commands");
            }
        }
        Check(catalog.Find("tool.dual") != nullptr, "catalog Find resolves the tool id");
        host.Stop();
    }

    // ---- 8. 能力位决定可用性：没有 toast 就不声明 TOAST ----
    {
        SetEnvOverride(nullptr);
        PluginHost noToast(AIRUI_CTX_UI);
        noToast.SetExeDir(root);
        noToast.SetDirectory(onlyDir);   // tool-hello 需要 log + toast
        Check(noToast.Start() == 0, "tool-hello is rejected when toast is not provided");
        const ToolEntry* hello = noToast.Registry().Find("tool.hello", AIRUI_CTX_UI);
        Check(hello && !hello->available, "missing toast capability leaves hello unavailable");
        Check(hello && Contains(hello->lastError, "toast"),
              "capability rejection names toast");
        noToast.Stop();

        PluginHost withToast(AIRUI_CTX_UI);
        withToast.SetExeDir(root);
        withToast.SetDirectory(onlyDir);
        withToast.SetToast([](const std::string&, const std::string&, int) {});
        Check(withToast.Start() == 1, "tool-hello loads once toast is provided");
        ToolCatalog catalog(withToast.Registry());
        Check(catalog.Groups().size() == 1 &&
              catalog.Groups()[0].items.size() == 1 &&
              catalog.Groups()[0].items[0].id == "tool.hello",
              "tool-hello projects into the catalog");
        withToast.Stop();
    }

    SetEnvOverride(nullptr);
    fs::remove_all(fs::path(root), ec);

    if (g_failures == 0) {
        std::printf("PASS\n");
        return 0;
    }
    std::printf("FAILED: %d check(s)\n", g_failures);
    return 1;
}
