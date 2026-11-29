// ============================================================
// AirUI - tool_hello.cpp
// 工具插件样例：一份源码，四个声明（CMake 通过 AIRUI_TOOL_SAMPLE 选择）。
//
//   1 = tool-hello    contexts ["ui"]              lazy     （前台小工具）
//   2 = tool-beacon   contexts ["service"]         eager    （后台常驻）
//   3 = tool-abi2     同 1，但 abi() = 2                     （宿主必须拒绝）
//   4 = tool-dual     ui lazy + service eager               （双上下文样例）
//
// 样例只依赖 pluginapi/airui_tool_abi.h：没有 windows.h、没有 airui C++
// 头、没有 STL 跨边界。它把每次 create / 事件 / destroy 都经宿主 log()
// 报出来，契约测试据此断言事件确实到了 DLL。
// ============================================================
#include "pluginapi/airui_tool_abi.h"

#include <cstdio>
#include <cstring>

#if AIRUI_TOOL_SAMPLE == 2
#  define SAMPLE_ID       "tool.beacon"
#  define SAMPLE_NAME     "Beacon Tool"
#  define SAMPLE_ABI      1
#  define SAMPLE_CONTEXT  AIRUI_CTX_SERVICE
#  define SAMPLE_CONTEXTS "{\"name\":\"service\",\"requires\":[\"log\"],\"load\":{\"mode\":\"eager\",\"persistent\":true}}"
#elif AIRUI_TOOL_SAMPLE == 3
#  define SAMPLE_ID       "tool.abi2"
#  define SAMPLE_NAME     "ABI 2 Tool"
#  define SAMPLE_ABI      2
#  define SAMPLE_CONTEXT  AIRUI_CTX_UI
#  define SAMPLE_CONTEXTS "{\"name\":\"ui\",\"requires\":[\"log\"],\"load\":{\"mode\":\"lazy\"}}"
#elif AIRUI_TOOL_SAMPLE == 4
#  define SAMPLE_ID       "tool.dual"
#  define SAMPLE_NAME     "Dual Context Tool"
#  define SAMPLE_ABI      1
#  define SAMPLE_CONTEXT  (AIRUI_CTX_UI | AIRUI_CTX_SERVICE)
#  define SAMPLE_CONTEXTS "{\"name\":\"ui\",\"requires\":[\"log\"],\"load\":{\"mode\":\"lazy\"}}," \
                          "{\"name\":\"service\",\"requires\":[\"log\",\"alloc\"],\"load\":{\"mode\":\"eager\",\"persistent\":true}}"
#else
#  define SAMPLE_ID       "tool.hello"
#  define SAMPLE_NAME     "Hello Tool"
#  define SAMPLE_ABI      1
#  define SAMPLE_CONTEXT  AIRUI_CTX_UI
#  define SAMPLE_CONTEXTS "{\"name\":\"ui\",\"requires\":[\"log\",\"toast\"],\"load\":{\"mode\":\"lazy\"}}"
#endif

#define SAMPLE_ABI_TEXT_1 "1"
#define SAMPLE_ABI_TEXT_2 "2"
#define SAMPLE_ABI_TEXT_(n) SAMPLE_ABI_TEXT_##n
#define SAMPLE_ABI_TEXT(n) SAMPLE_ABI_TEXT_(n)

namespace {

// 清单里刻意留一个宿主不认识的键（"extra"），用来验证"未知字段整段跳过"。
const char kManifest[] =
    "{\"schema\":1,\"id\":\"" SAMPLE_ID "\","
    "\"name\":\"" SAMPLE_NAME "\",\"version\":\"1.0.0\","
    "\"abi\":" SAMPLE_ABI_TEXT(SAMPLE_ABI) ","
    "\"contexts\":[" SAMPLE_CONTEXTS "],"
    "\"nav\":{\"group\":\"Tools\",\"label\":\"Hello\",\"order\":10},"
    "\"commands\":[\"hello_ping\"],"
    "\"extra\":{\"unknown\":[1,2,{\"deep\":true}],\"note\":\"ignored\"}}";

struct Instance
{
    const AiruiHostApi* host;
    AiruiContext        context;
    int                 events;
};

void Log(const AiruiHostApi* host, const char* text)
{
    if (host && host->log) host->log(host->ctx, 0, text);
}

} // namespace

extern "C" {

AIRUI_TOOL_EXPORT uint32_t AIRUI_TOOL_CALL airui_tool_abi(void)
{
    return SAMPLE_ABI;
}

AIRUI_TOOL_EXPORT const char* AIRUI_TOOL_CALL airui_tool_manifest(void)
{
    return kManifest;
}

AIRUI_TOOL_EXPORT void* AIRUI_TOOL_CALL
airui_tool_create(const AiruiHostApi* host, AiruiContext context)
{
    // 契约：宿主表必须完整到我们认识的版本；内存一律走宿主分配器。
    if (!host || host->abi != AIRUI_TOOL_ABI) return nullptr;
    if ((SAMPLE_CONTEXT & context) == 0) return nullptr;   // 未声明的上下文
    if (!host->alloc || !host->free) return nullptr;

    void* memory = host->alloc(host->ctx, sizeof(Instance));
    if (!memory) return nullptr;

    Instance* instance = static_cast<Instance*>(memory);
    instance->host    = host;
    instance->context = context;
    instance->events  = 0;

    Log(host, SAMPLE_ID " create");
    return instance;
}

AIRUI_TOOL_EXPORT void AIRUI_TOOL_CALL
airui_tool_destroy(void* handle, AiruiContext context)
{
    Instance* instance = static_cast<Instance*>(handle);
    if (!instance) return;

    const AiruiHostApi* host = instance->host;
    char line[96] = {0};
    std::snprintf(line, sizeof(line), "%s destroy events=%d",
                  SAMPLE_ID, instance->events);
    Log(host, line);

    // 谁分配谁释放：instance 来自 host->alloc，归还给 host->free。
    if (host && host->free) host->free(host->ctx, instance);
    (void)context;
}

AIRUI_TOOL_EXPORT int AIRUI_TOOL_CALL
airui_tool_on_event(void* handle, AiruiContext context, const AiruiToolEvent* event)
{
    Instance* instance = static_cast<Instance*>(handle);
    if (!instance || !event) return AIRUI_TOOL_RESULT_ERROR;

    ++instance->events;
    char line[128] = {0};
    std::snprintf(line, sizeof(line), "%s event type=%u key=%s",
                  SAMPLE_ID,
                  static_cast<unsigned>(event->type),
                  event->key ? event->key : "-");
    Log(instance->host, line);
    (void)context;

    // COMMAND 认领自己的命令；其余事件按已处理返回，宿主不再分发。
    if (event->type == AIRUI_TOOL_EVT_COMMAND) {
        return (event->key && std::strcmp(event->key, "hello_ping") == 0)
             ? AIRUI_TOOL_RESULT_OK
             : AIRUI_TOOL_RESULT_UNHANDLED;
    }
    return AIRUI_TOOL_RESULT_OK;
}

} // extern "C"
