// ============================================================
// AirUI - tool manifest + registry test (platform-free)
//
// 工具插件的"声明"语义（contexts / load.mode / requires）和发现结果
// 表都必须与平台无关：两个宿主共用同一份解析，管理页也读同一张表。
// 因此这里不 include 任何平台头，Windows / Linux / macOS 都跑同一份断言。
// ============================================================
#include "pluginapi/airui_tool_abi.h"
#include "toolbox/ToolManifest.h"
#include "toolbox/ToolRegistry.h"

#include <cstdio>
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

bool Contains(const std::string& haystack, const char* needle)
{
    return haystack.find(needle) != std::string::npos;
}

// 与计划书示例同形：前台页面 + 后台常驻，双上下文。
const char* kFullManifest = R"({
  "schema": 1,
  "id": "tool.filewatch",
  "name": "文件监控",
  "version": "1.0.0",
  "abi": 1,
  "min_host": "1.0.0",
  "contexts": [
    { "name": "ui", "requires": ["ipc", "toast", "config"],
      "load": { "mode": "lazy", "ui_thread": false } },
    { "name": "service", "requires": ["db", "notify_refresh", "peer"],
      "load": { "mode": "eager", "persistent": true } }
  ],
  "nav": { "group": "功能模块", "label": "文件监控", "order": 20 },
  "ui": { "kind": "list" },
  "commands": ["toggle_watch", "clear"]
})";

} // namespace

int main()
{
    // ---- 完整清单：两个上下文、能力位、导航与命令 ----
    {
        ToolManifest manifest;
        std::string error;
        Check(ToolManifest::Parse(kFullManifest, manifest, error),
              "full manifest parses");
        if (!error.empty()) std::printf("  error: %s\n", error.c_str());

        Check(manifest.id == "tool.filewatch", "id");
        Check(manifest.version == "1.0.0", "version");
        Check(manifest.abi == 1, "abi");
        Check(manifest.navGroup == "功能模块", "nav group is UTF-8");
        Check(manifest.navLabel == "文件监控", "nav label is UTF-8");
        Check(manifest.navOrder == 20, "nav order");
        Check(manifest.commands.size() == 2, "commands parsed");

        const ToolContextDecl* ui = manifest.FindContext(AIRUI_CTX_UI);
        const ToolContextDecl* svc = manifest.FindContext(AIRUI_CTX_SERVICE);
        Check(ui && svc, "both contexts declared");
        Check(ui && ui->mode == AIRUI_LOAD_LAZY, "ui keeps declared lazy");
        Check(svc && svc->mode == AIRUI_LOAD_EAGER, "service keeps declared eager");
        Check(svc && svc->persistent, "service persistent flag");
        Check(ui && ui->requiredCaps == (AIRUI_TOOL_CAP_IPC | AIRUI_TOOL_CAP_TOAST |
                                     AIRUI_TOOL_CAP_CONFIG),
              "ui requires maps to capability bits");
        Check(svc && svc->requiredCaps == (AIRUI_TOOL_CAP_DB |
                                       AIRUI_TOOL_CAP_NOTIFY_REFRESH |
                                       AIRUI_TOOL_CAP_PEER),
              "service requires maps to capability bits");
        Check(manifest.HasContext(AIRUI_CTX_UI), "HasContext(ui)");
        Check(!manifest.HasContext(static_cast<AiruiContext>(4)), "HasContext(unknown) is false");
    }

    // ---- 简写形式 ["ui"] / ["service"]，默认时机 ----
    {
        ToolManifest manifest;
        std::string error;
        Check(ToolManifest::Parse(
                  R"({"schema":1,"id":"tool.a","name":"A","version":"1","abi":1,
                      "contexts":["ui","service"]})",
                  manifest, error),
              "string shorthand contexts parse");
        Check(manifest.contexts.size() == 2, "two shorthand contexts");
        Check(manifest.FindContext(AIRUI_CTX_UI)->mode == AIRUI_LOAD_LAZY,
              "ui defaults to lazy");
        Check(manifest.FindContext(AIRUI_CTX_SERVICE)->mode == AIRUI_LOAD_EAGER,
              "service defaults to eager");
        Check(manifest.FindContext(AIRUI_CTX_UI)->requiredCaps == 0,
              "shorthand has no requires");
    }

    // ---- 未知字段整段跳过（含嵌套） ----
    {
        ToolManifest manifest;
        std::string error;
        Check(ToolManifest::Parse(
                  R"({"schema":1,"id":"tool.b","name":"B","version":"1","abi":1,
                      "contexts":[{"name":"ui","extra":{"deep":[1,{"x":true}]}}],
                      "meta":{"a":[1,2,3]}})",
                  manifest, error),
              "unknown fields are skipped");
        Check(manifest.HasContext(AIRUI_CTX_UI), "context still parsed");
    }

    // ---- 转义与 \u 转为 UTF-8 ----
    {
        ToolManifest manifest;
        std::string error;
        Check(ToolManifest::Parse(
                  R"({"schema":1,"id":"tool.c","name":"A\"B\u4E2D","version":"1","abi":1,
                      "contexts":["ui"]})",
                  manifest, error),
              "escaped manifest parses");
        Check(manifest.name == "A\"B\xE4\xB8\xAD", "escapes decode to UTF-8");
    }

    // ---- 拒绝非法清单，并给出可读原因 ----
    {
        struct Bad { const char* json; const char* needle; const char* what; };
        const Bad cases[] = {
            { R"({"schema":1,"id":"x","version":"1","abi":1,"contexts":["ui"],)",
              "", "unterminated JSON is rejected" },
            { R"({"schema":2,"id":"x","name":"X","version":"1","abi":1,"contexts":["ui"]})",
              "schema", "schema 2 is rejected" },
            { R"({"schema":1,"name":"X","version":"1","abi":1,"contexts":["ui"]})",
              "id", "missing id is rejected" },
            { R"({"schema":1,"id":"x","name":"X","version":"1","abi":1})",
              "contexts", "missing contexts is rejected" },
            { R"({"schema":1,"id":"x","name":"X","version":"1","abi":1,"contexts":[]})",
              "contexts", "empty contexts is rejected" },
            { R"({"schema":1,"id":"x","name":"X","version":"1","abi":1,"contexts":["ui","ui"]})",
              "重复", "duplicate context is rejected" },
            { R"({"schema":1,"id":"x","name":"X","version":"1","abi":1,
                  "contexts":[{"name":"service","load":{"mode":"lazy"}}]})",
              "lazy", "service lazy is rejected" },
            { R"({"schema":1,"id":"x","name":"X","version":"1","abi":1,
                  "contexts":[{"name":"ui","requires":["telepathy"]}]})",
              "能力", "unknown capability is rejected" },
            { R"({"schema":1,"id":"x","name":"X","version":"1","abi":1,"contexts":["desktop"]})",
              "ui", "unknown context name is rejected" },
            { R"({"schema":1} trailing)", "", "trailing garbage is rejected" },
        };

        for (const Bad& item : cases) {
            ToolManifest manifest;
            std::string error;
            const bool ok = ToolManifest::Parse(item.json, manifest, error);
            Check(!ok, item.what);
            if (ok) continue;
            Check(!error.empty(), "rejection carries a reason");
            if (item.needle[0] != '\0') {
                Check(Contains(error, item.needle), "reason mentions the field");
            }
            Check(manifest.id.empty(), "failed parse leaves output untouched");
        }
    }

    // ---- 名称 / 位映射 ----
    {
        Check(CapsFromName("log") == AIRUI_TOOL_CAP_LOG, "caps: log");
        Check(CapsFromName("db") == AIRUI_TOOL_CAP_DB, "caps: db");
        Check(CapsFromName("toast") == AIRUI_TOOL_CAP_TOAST, "caps: toast");
        Check(CapsFromName("unknown") == 0, "caps: unknown is zero");
        Check(std::string(ContextName(AIRUI_CTX_UI)) == "ui", "context name: ui");
        Check(std::string(ContextName(AIRUI_CTX_SERVICE)) == "service",
              "context name: service");
        Check(std::string(LoadModeName(AIRUI_LOAD_BACKGROUND)) == "background",
              "load mode name: background");
    }

    // ---- 注册表：复合键、替换、按上下文列举、LastError ----
    {
        ToolRegistry registry;
        int logLines = 0;
        registry.SetLog([&logLines](const std::string& line) {
            ++logLines;
            if (line.rfind("[tool] ", 0) != 0) ++g_failures;
        });

        ToolEntry ui;
        ui.id = "tool.one";
        ui.context = AIRUI_CTX_UI;
        ui.available = true;
        ui.declaredMode = AIRUI_LOAD_LAZY;
        ui.actualMode = AIRUI_LOAD_LAZY;
        registry.Register(ui);

        ToolEntry svc;
        svc.id = "tool.one";
        svc.context = AIRUI_CTX_SERVICE;
        svc.available = true;
        svc.declaredMode = AIRUI_LOAD_EAGER;
        svc.actualMode = AIRUI_LOAD_EAGER;
        registry.Register(svc);

        ToolEntry second;
        second.id = "tool.two";
        second.context = AIRUI_CTX_UI;
        second.available = false;
        second.lastError = "位数不匹配";
        registry.Register(second);

        Check(registry.Count() == 3, "registry keys on (id, context)");
        Check(registry.Available("tool.one", AIRUI_CTX_UI), "ui entry available");
        Check(registry.Available("tool.one", AIRUI_CTX_SERVICE), "service entry available");
        Check(!registry.Available("tool.two", AIRUI_CTX_UI), "failed entry unavailable");
        Check(registry.LastError("tool.two", AIRUI_CTX_UI) == "位数不匹配",
              "LastError returns the reason");
        Check(registry.LastError("missing", AIRUI_CTX_UI).empty(),
              "LastError is empty for unknown ids");

        const std::vector<ToolEntry> uiList = registry.List(AIRUI_CTX_UI);
        Check(uiList.size() == 2, "List(ui) only returns ui entries");
        Check(uiList[0].id == "tool.one" && uiList[1].id == "tool.two",
              "List keeps registration order");
        Check(registry.List(AIRUI_CTX_SERVICE).size() == 1, "List(service)");

        // 同键替换：不追加、保留位置，可用性可以被失败覆盖。
        ToolEntry retry = second;
        retry.available = true;
        retry.lastError.clear();
        registry.Register(retry);
        Check(registry.Count() == 3, "same key replaces instead of appending");
        Check(registry.List(AIRUI_CTX_UI)[1].id == "tool.two",
              "replacement keeps its slot");
        Check(registry.Available("tool.two", AIRUI_CTX_UI), "replacement updates state");
        Check(logLines == 4, "every Register is logged once");

        registry.Clear();
        Check(registry.Count() == 0, "Clear empties the registry");
    }

    if (g_failures == 0) {
        std::printf("PASS\n");
        return 0;
    }
    std::printf("FAILED: %d check(s)\n", g_failures);
    return 1;
}
