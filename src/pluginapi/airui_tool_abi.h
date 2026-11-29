#pragma once
/* ============================================================
 * AirUI - airui_tool_abi.h
 * 工具箱插件（tool plugin）与宿主进程之间的稳定 C ABI。
 *
 * 与绘制后端插件（airui_plugin_abi.h）是两条独立 ABI，版本号互不影响。
 * 边界上只允许 POD、整数、UTF-8 const char*：不传 wchar_t、STL 容器、
 * C++ 对象或函数指针之外的任何东西，因此插件 DLL 不需要链接宿主 CRT。
 *
 * 两个正交维度由插件自己声明（manifest），宿主只做过滤：
 *   1) contexts[]  —— 加载到哪个进程（UI 前台 / service 后台 / 两者）
 *   2) load.mode   —— eager / lazy / background
 * 二者都在 ABI v1 就定死，避免以后破坏性改版。
 *
 * 版本规则：函数形状变化才 bump AIRUI_TOOL_ABI，宿主严格相等校验；
 * 结构体一律带 size 字段做前向兼容，新增能力走 caps 位而不是新版本。
 * ============================================================ */
#include <stddef.h>
#include <stdint.h>

#define AIRUI_TOOL_ABI 1

#ifdef _WIN32
#  define AIRUI_TOOL_CALL __cdecl
#  if defined(AIRUI_TOOL_BUILD)
#    define AIRUI_TOOL_EXPORT __declspec(dllexport)
#  else
#    define AIRUI_TOOL_EXPORT
#  endif
#else
#  define AIRUI_TOOL_CALL
#  define AIRUI_TOOL_EXPORT __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- 导出符号名（宿主用 GetProcAddress / dlsym 解析） ---- */
#define AIRUI_TOOL_FN_ABI      "airui_tool_abi"
#define AIRUI_TOOL_FN_MANIFEST "airui_tool_manifest"
#define AIRUI_TOOL_FN_CREATE   "airui_tool_create"
#define AIRUI_TOOL_FN_DESTROY  "airui_tool_destroy"
#define AIRUI_TOOL_FN_EVENT    "airui_tool_on_event"

/* 加载上下文。声明是位掩码，同一份 DLL 可被两个进程各加载一次。 */
typedef enum AiruiContext
{
    AIRUI_CTX_UI      = 1,
    AIRUI_CTX_SERVICE = 2
} AiruiContext;

/* 加载时机。service 侧强制 eager；UI 侧三者都允许。 */
typedef enum AiruiLoadMode
{
    AIRUI_LOAD_EAGER      = 0,
    AIRUI_LOAD_LAZY       = 1,
    AIRUI_LOAD_BACKGROUND = 2
} AiruiLoadMode;

/* 宿主能力位。manifest 的 contexts[].requires 用字符串声明，
 * 宿主按本上下文的实际位掩码校验；缺能力只禁用该上下文。 */
enum
{
    AIRUI_TOOL_CAP_LOG            = 1u << 0,
    AIRUI_TOOL_CAP_ALLOC          = 1u << 1,
    AIRUI_TOOL_CAP_IPC            = 1u << 2,
    AIRUI_TOOL_CAP_TOAST          = 1u << 3,
    AIRUI_TOOL_CAP_TIMER          = 1u << 4,
    AIRUI_TOOL_CAP_CONFIG         = 1u << 5,
    AIRUI_TOOL_CAP_INVALIDATE     = 1u << 6,
    AIRUI_TOOL_CAP_NOTIFY_REFRESH = 1u << 7,
    AIRUI_TOOL_CAP_PEER           = 1u << 8,
    AIRUI_TOOL_CAP_DB             = 1u << 9
};

typedef enum AiruiToolEventType
{
    AIRUI_TOOL_EVT_SHOW            = 1,
    AIRUI_TOOL_EVT_HIDE            = 2,
    AIRUI_TOOL_EVT_COMMAND         = 3,
    AIRUI_TOOL_EVT_TIMER           = 4,
    AIRUI_TOOL_EVT_REFRESH         = 5,
    AIRUI_TOOL_EVT_SETTING_CHANGED = 6,
    AIRUI_TOOL_EVT_QUERY_ROWS      = 7,
    AIRUI_TOOL_EVT_CONTEXT_READY   = 8,
    AIRUI_TOOL_EVT_PEER_MESSAGE    = 9,
    AIRUI_TOOL_EVT_SUSPEND         = 10,
    AIRUI_TOOL_EVT_RESUME          = 11
} AiruiToolEventType;

/* on_event 返回值。负数表示失败，宿主记日志；非负即接受。 */
enum
{
    AIRUI_TOOL_RESULT_ERROR     = -1,
    AIRUI_TOOL_RESULT_OK        = 0,
    AIRUI_TOOL_RESULT_UNHANDLED = 1
};

/* ------------------------------------------------------------
 * HostApi：宿主能力的唯一入口。
 *
 * 每个上下文实例拿到一份自己的表：abi/size/caps/context 由宿主填写，
 * plugins 只读。返回字符串一律 UTF-8，缓冲区由宿主 alloc 分配、
 * 插件用 free 释放；manifest() 返回 DLL 内静态存储，宿主只读。
 * ------------------------------------------------------------ */
typedef void (AIRUI_TOOL_CALL *AiruiToolLogFn)(void* ctx, int level, const char* utf8);
typedef void* (AIRUI_TOOL_CALL *AiruiToolAllocFn)(void* ctx, size_t bytes);
typedef void (AIRUI_TOOL_CALL *AiruiToolFreeFn)(void* ctx, void* block);
typedef int (AIRUI_TOOL_CALL *AiruiToolIpcFn)(void* ctx, const char* request_utf8, char** out_utf8);
typedef void (AIRUI_TOOL_CALL *AiruiToolToastFn)(void* ctx, const char* title_utf8,
                                                 const char* body_utf8, int kind);
typedef int (AIRUI_TOOL_CALL *AiruiToolConfigGetFn)(void* ctx, const char* key_utf8, char** out_utf8);
typedef int (AIRUI_TOOL_CALL *AiruiToolConfigSetFn)(void* ctx, const char* key_utf8,
                                                    const char* value_utf8);
typedef void (AIRUI_TOOL_CALL *AiruiToolTimerFn)(void* user, uint32_t id);
typedef uint32_t (AIRUI_TOOL_CALL *AiruiToolSetTimerFn)(void* ctx, uint32_t ms,
                                                        AiruiToolTimerFn cb, void* user);
typedef void (AIRUI_TOOL_CALL *AiruiToolKillTimerFn)(void* ctx, uint32_t id);
typedef void (AIRUI_TOOL_CALL *AiruiToolVoidFn)(void* ctx);
typedef int (AIRUI_TOOL_CALL *AiruiToolPeerNotifyFn)(void* ctx, const char* key_utf8,
                                                     const char* payload_utf8);
typedef int (AIRUI_TOOL_CALL *AiruiToolPeerStateFn)(void* ctx, AiruiContext peer, int* running);

typedef struct AiruiHostApi
{
    uint32_t abi;        /* AIRUI_TOOL_ABI */
    uint32_t size;       /* sizeof(AiruiHostApi)，插件按它判断字段可用性 */
    uint64_t caps;       /* 本上下文的 AIRUI_TOOL_CAP_* 位掩码 */
    AiruiContext context;/* 本实例运行在哪个上下文 */
    void* ctx;           /* 宿主私有指针，原样回传 */

    AiruiToolLogFn        log;
    AiruiToolAllocFn      alloc;
    AiruiToolFreeFn       free;
    AiruiToolIpcFn        ipc_request;
    AiruiToolToastFn      toast;
    AiruiToolConfigGetFn  config_get;
    AiruiToolConfigSetFn  config_set;
    AiruiToolSetTimerFn   set_timer;
    AiruiToolKillTimerFn  kill_timer;
    AiruiToolVoidFn       invalidate;
    AiruiToolVoidFn       notify_refresh;
    AiruiToolPeerNotifyFn notify_peer;
    AiruiToolPeerStateFn  peer_state;
} AiruiHostApi;

/* ------------------------------------------------------------
 * 事件 POD。不传任何窗口消息结构。
 * key / payload 指向宿主在本次调用期间持有的存储，插件不得保存指针。
 * ------------------------------------------------------------ */
typedef struct AiruiToolEvent
{
    uint32_t      size;          /* sizeof(AiruiToolEvent) */
    uint32_t      type;          /* AiruiToolEventType */
    AiruiContext  from;          /* 事件来自哪个上下文（peer 消息时有用） */
    const char*   key;           /* 命令 / 设置键 / peer 键，可为 NULL */
    int64_t       a;             /* 通用负载：行数、开关状态等 */
    int64_t       b;             /* 通用负载 */
    const char*   payload_utf8;  /* 可为 NULL */
} AiruiToolEvent;

/* ------------------------------------------------------------
 * 插件导出符号。
 *
 * abi()      -> AIRUI_TOOL_ABI；宿主严格相等，不等即拒绝。
 * manifest() -> UTF-8 JSON，DLL 内静态存储，进程生命周期内有效。
 * create()   -> 实例指针；失败返回 NULL。service 分支不得碰 UI。
 * destroy()  -> 释放 create 的资源（宿主 alloc 的内存由插件用 free 归还）。
 * on_event() -> 处理宿主事件，返回 AIRUI_TOOL_RESULT_*。
 * ------------------------------------------------------------ */
typedef uint32_t (AIRUI_TOOL_CALL *AiruiToolAbiFn)(void);
typedef const char* (AIRUI_TOOL_CALL *AiruiToolManifestFn)(void);
typedef void* (AIRUI_TOOL_CALL *AiruiToolCreateFn)(const AiruiHostApi* host, AiruiContext context);
typedef void (AIRUI_TOOL_CALL *AiruiToolDestroyFn)(void* instance, AiruiContext context);
typedef int (AIRUI_TOOL_CALL *AiruiToolEventFn)(void* instance, AiruiContext context,
                                                const AiruiToolEvent* event);

#ifdef __cplusplus
} /* extern "C" */
#endif
