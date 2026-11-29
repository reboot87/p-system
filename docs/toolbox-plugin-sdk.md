# 工具箱插件 SDK（工具插件作者文档）

> 状态：**v0.9 已完成**（ABI / 清单 / 注册表 / 装载器 / 后台宿主 / 样例 / 契约测试）
> 日期：2026-11-29　对应规划：`docs/toolbox-plugin-plan.md`
> 适用 ABI：`AIRUI_TOOL_ABI = 1`（`src/pluginapi/airui_tool_abi.h`）

本文面向**写工具插件的人**：只讲怎么声明、怎么编译、边界上能做什么。
宿主内部实现（注册表、装载顺序、软卸载）见规划文档 §3；本页只写契约。

---

## 1. 一分钟版本

- 工具插件是一个 **普通 DLL**（x64 或 x86，与宿主同位数），导出 5 个 C 符号。
- 只 include `pluginapi/airui_tool_abi.h`，**不要** include AirUI 的 C++ 头、
  不要 include `<windows.h>`、不要把 STL 类型带过边界。
- 插件**自己**在清单里声明：进哪个进程（`contexts[]`）和什么时候加载
  （`load.mode`）。宿主只做过滤，不替插件决定。
- 字符串一律 UTF-8 `const char*`；内存一律走宿主 `alloc` / `free`。
- 一份 DLL 可以被前台和后台**各加载一次**，是两个互不干扰的实例。
- 宿主从 `<exe 目录>\plugins`（或环境变量 `AIRUI_TOOL_DLL`）发现插件，
  扫描该目录与一层子目录；不声明 `service` 的插件在服务进程**不会被
  `create`、也不进入注册表**（清单在 DLL 里，读取时需要 `LoadLibraryW`）。

最小可用插件（完整可编译示例见 `samples/tool-hello/tool_hello.cpp`）：

```c
#include "pluginapi/airui_tool_abi.h"

static const char kManifest[] =
    "{\"schema\":1,\"id\":\"tool.mine\",\"name\":\"我的工具\","
    "\"version\":\"1.0.0\",\"abi\":1,\"contexts\":[\"ui\"]}";

AIRUI_TOOL_EXPORT uint32_t AIRUI_TOOL_CALL airui_tool_abi(void) { return AIRUI_TOOL_ABI; }
AIRUI_TOOL_EXPORT const char* AIRUI_TOOL_CALL airui_tool_manifest(void) { return kManifest; }

AIRUI_TOOL_EXPORT void* AIRUI_TOOL_CALL
airui_tool_create(const AiruiHostApi* host, AiruiContext context)
{
    if (!host || host->abi != AIRUI_TOOL_ABI) return 0;
    if (context != AIRUI_CTX_UI) return 0;
    return host->alloc(host->ctx, 1);          /* 实例内存走宿主分配器 */
}

AIRUI_TOOL_EXPORT void AIRUI_TOOL_CALL
airui_tool_destroy(void* instance, AiruiContext context)
{
    (void)context;
    /* 归还时也要走宿主 free —— 见 §6 */
}

AIRUI_TOOL_EXPORT int AIRUI_TOOL_CALL
airui_tool_on_event(void* instance, AiruiContext context, const AiruiToolEvent* event)
{
    (void)instance; (void)context;
    return event ? AIRUI_TOOL_RESULT_OK : AIRUI_TOOL_RESULT_ERROR;
}
```

---

## 2. 导出符号

宿主用 `GetProcAddress`（Windows）按**固定的 C 名字**解析；符号名宏在 ABI 头里：

| 宏 | 实际符号 | 形状 | 用途 |
|---|---|---|---|
| `AIRUI_TOOL_FN_ABI` | `airui_tool_abi` | `uint32_t(void)` | 返回 `AIRUI_TOOL_ABI`，宿主**严格相等**校验 |
| `AIRUI_TOOL_FN_MANIFEST` | `airui_tool_manifest` | `const char*(void)` | UTF-8 JSON，DLL 内静态存储 |
| `AIRUI_TOOL_FN_CREATE` | `airui_tool_create` | `void*(const AiruiHostApi*, AiruiContext)` | 建实例；失败返回 `NULL` |
| `AIRUI_TOOL_FN_DESTROY` | `airui_tool_destroy` | `void(void*, AiruiContext)` | 释放实例 |
| `AIRUI_TOOL_FN_EVENT` | `airui_tool_on_event` | `int(void*, AiruiContext, const AiruiToolEvent*)` | 处理事件 |

调用约定由 `AIRUI_TOOL_CALL` 统一（Windows 上是 `__cdecl`，其它平台为空）。
导出用 `AIRUI_TOOL_EXPORT`：Windows 下是 `__declspec(dllexport)`，**编译插件时
必须定义 `AIRUI_TOOL_BUILD=1`**，否则不会导出。

> 缺任何一个符号，宿主拒绝加载并给出「缺少导出符号 xxx」，不会崩溃。

---

## 3. 清单（manifest）

`airui_tool_manifest()` 返回 UTF-8 JSON。只解析下面这些键，**其它键整段跳过**——
插件可以带自己的展示信息，不必因宿主版本旧而失败。

```json
{
  "schema": 1,
  "id": "tool.filewatch",
  "name": "文件监控",
  "version": "1.0.0",
  "abi": 1,
  "contexts": [
    { "name": "ui",      "requires": ["ipc", "toast", "config"],
      "load": { "mode": "lazy" } },
    { "name": "service", "requires": ["db", "notify_refresh", "peer"],
      "load": { "mode": "eager", "persistent": true } }
  ],
  "nav": { "group": "功能模块", "label": "文件监控", "order": 20 },
  "commands": ["toggle_watch", "clear"]
}
```

### 3.1 必填与校验

| 键 | 必填 | 规则 |
|---|---|---|
| `schema` | ✅ | 目前只接受 `1` |
| `id` | ✅ | 全局唯一；注册表按 `(id, context)` 去重 |
| `version` | ✅ | 非空字符串（宿主只展示，不比较） |
| `abi` | ✅ | 必须等于 `airui_tool_abi()` 的返回值 |
| `contexts` | ✅ | 非空数组，不能重复声明同一上下文 |
| `name` / `nav` / `commands` | ❌ | 缺省为空；`nav` 供后续导航使用 |

解析失败一律**拒绝加载**并给出可读原因（`manifest 第 N 字节: …` 或字段级提示），
不会静默改写成默认值。

### 3.2 `contexts[]`：两个正交维度之一

两种写法等价：

```json
"contexts": ["ui", "service"]                                  // 简写
"contexts": [{ "name": "ui" }, { "name": "service" }]          // 展开
```

- 每个元素是 `ui` 或 `service`，各代表「要被哪个进程加载」。
- 同一份 DLL 被两个进程加载时，是**两个独立实例**：各自 `create` / `destroy`，
  各自的 handle 不共享、不串用。
- 宿主扫描目录时按自己所在上下文过滤：声明里没有它的插件**不会 `create`、
  不进入注册表**（`ui-only` 插件在服务进程不产生实例；清单读取仍会短暂
  `LoadLibraryW`，物理卸载不在 v1.x 承诺内）。

### 3.3 `load.mode`：加载时机

| 值 | 含义 | UI 上下文 | service 上下文 |
|---|---|---|---|
| `eager` | 宿主启动即 `create` | ✅ | ✅ 且为默认 |
| `lazy` | 首次事件（进入工具 / 触发命令）才 `create` | ✅ 且为默认 | ❌ **清单错误** |
| `background` | 启动后后台预加载，不阻塞首屏 | ✅ | ✅ |

- 缺省：UI → `lazy`，service → `eager`。
- **service 不接受 `lazy`**：后台采集不能等用户点开。写了就报错，不静默改写。
- `persistent: true` 表示该上下文随宿主常驻（目前只记录，供管理页使用）。

### 3.4 `requires`：能力声明

`requires` 用字符串列出本上下文用到的宿主能力，宿主按自己的能力位校验，
**缺任何一项就禁用该上下文**（另一个上下文不受影响）。可用名字：

`log` / `alloc` / `ipc` / `toast` / `timer` / `config` / `invalidate` /
`notify_refresh` / `peer` / `db`。

写错名字（宿主不认识）会直接拒绝，避免「声明了没生效」的静默降级。

---

## 4. 宿主能力表 `AiruiHostApi`

每个实例拿到**自己的一份**表：`abi` / `size` / `caps` / `context` / `ctx` 由宿主
填写，插件只读。

```c
uint32_t abi;          /* AIRUI_TOOL_ABI */
uint32_t size;         /* sizeof(AiruiHostApi)，按它判断字段是否可用 */
uint64_t caps;         /* 本上下文实际提供的能力位 */
AiruiContext context;  /* 本实例运行在哪个上下文 */
void* ctx;             /* 宿主私有指针，原样回传 */

log(ctx, level, utf8);
alloc(ctx, bytes) -> void*;
free(ctx, block);
ipc_request(ctx, request_utf8, char** out_utf8) -> int;
toast(ctx, title_utf8, body_utf8, kind);
config_get(ctx, key_utf8, char** out_utf8) -> int;
config_set(ctx, key_utf8, value_utf8) -> int;
set_timer(ctx, ms, cb, user) -> uint32_t;   /* 返回 timer id */
kill_timer(ctx, id);
invalidate(ctx);
notify_refresh(ctx);
notify_peer(ctx, key_utf8, payload_utf8) -> int;
peer_state(ctx, peer, int* running) -> int;
```

- **前向兼容**：用 `host->size >= offsetof(AiruiHostApi, 某字段) + sizeof(...)`
  判断字段是否存在，不要假设表永远这么长。
- **能力位**：`host->caps` 与清单的 `requires` 对应；不要在没声明 `toast` 时
  调 `toast`（表里仍可能是非空指针，但宿主不保证语义）。
- **字符串所有权**：`ipc_request` / `config_get` 返回的 `char*` 由宿主 `alloc`
  分配，插件用 `host->free` 释放；`manifest` 返回的是 DLL 内静态存储，宿主只读
  不释放（所以插件不要 `free` 它）。

---

## 5. 事件 `AiruiToolEvent`

```c
typedef struct AiruiToolEvent {
    uint32_t     size;          /* sizeof(AiruiToolEvent) */
    uint32_t     type;          /* AiruiToolEventType */
    AiruiContext from;          /* 来自哪个上下文（peer 消息时有意义） */
    const char*  key;           /* 命令 / 设置键 / peer 键，可为 NULL */
    int64_t      a, b;          /* 通用负载 */
    const char*  payload_utf8;  /* 可为 NULL */
} AiruiToolEvent;
```

事件类型：`SHOW` / `HIDE` / `COMMAND` / `TIMER` / `REFRESH` / `SETTING_CHANGED` /
`QUERY_ROWS` / `CONTEXT_READY` / `PEER_MESSAGE` / `SUSPEND` / `RESUME`。
**不传任何窗口消息结构**，插件拿不到 `HWND` / `HDC` / 消息常量。

返回值：

| 值 | 含义 |
|---|---|
| `AIRUI_TOOL_RESULT_OK` (0) | 已处理 |
| `AIRUI_TOOL_RESULT_UNHANDLED` (1) | 不是我的（宿主可继续分发） |
| `AIRUI_TOOL_RESULT_ERROR` (-1) | 失败，宿主记 `[tool]` 日志 |

`key` / `payload_utf8` 只在**本次调用期间**有效，插件不得保存指针。

---

## 6. 内存与生命周期

- **谁分配谁释放**：`create` 的实例内存请用 `host->alloc`，`destroy` 里用
  `host->free` 归还。宿主可能在插件卸载后继续存活，反之亦然。
- 实例在 `destroy` 之后不得再被使用；宿主保证不会在 `destroy` 后再调
  `on_event`。
- **软卸载**：宿主当前只做「销毁实例」，**不立即 `FreeLibrary`**。因此
  `destroy` 之后 DLL 的静态数据仍可能残留到进程结束，不要在静态区假设
  「卸载即重置」。物理卸载留待后续版本。
- `create` 返回 `NULL` 视为失败：该上下文标记不可用，原因写进 `[tool]` 日志。

---

## 7. 两个上下文分别做什么

| | `ui`（`airecord.exe`） | `service`（`airecordd.exe`） |
|---|---|---|
| 运行会话 | 交互桌面 | Session 0，无 UI |
| 可用能力 | 日志 / 分配 / IPC / Toast / 定时器 / 配置 / 重绘 / 刷新 / peer | **v0.9 实际只声明日志 / 分配**（DB / 刷新 / peer 待接线；声明了即判不可用） |
| 默认加载 | `lazy` | `eager`（强制） |
| 硬约束 | UI 线程回调 `SHOW` 时才碰界面 | **不得**建窗口、弹窗、依赖消息循环或 UI 库 |

写双上下文插件时：

- `create(host, ctx)` 必须按 `ctx` 分支，两条分支的依赖不要互相牵连
  （`service` 分支若静态链接了 UI 库，服务启动即失败）。
- `create` 只做纯初始化；界面操作放到 `ui` 上下文的 `SHOW` 事件里。
- 跨上下文联动走 `notify_peer` / `peer_state`，**不要**自己开管道或找窗口。
- 配置以服务侧为准；前台实例只读，要写就经 peer 请求。

---

## 8. 位数与 ABI

- **位数必须与宿主一致**。宿主在读 PE 头 `Machine` 时就拒绝不匹配的 DLL，
  不会走到 `LoadLibraryW`；错误信息是「架构不匹配（插件 0x…，宿主 0x…）」。
- **ABI 必须严格相等**。`airui_tool_abi()` 返回的数和 `AIRUI_TOOL_ABI` 不同
  （例如插件按旧版头编译），宿主拒绝并提示「ABI 不匹配（插件 N，宿主 M）」。
- 宿主与插件**一起重建**才能保证 ABI 一致；不要拿旧 DLL 配新宿主。
- 需要同时支持 x64 与 x86 时，分别产出两份 DLL，文件名带位数，按宿主位数分发。

---

## 9. 编译与集成

插件只依赖 `src/pluginapi/airui_tool_abi.h`，最小 CMake：

```cmake
add_library(tool-mine SHARED tool_mine.cpp)
target_link_libraries(tool-mine PRIVATE airui-tool-sdk)   # include + AIRUI_TOOL_BUILD=1
set_target_properties(tool-mine PROPERTIES
    OUTPUT_NAME "tool-mine"
    RUNTIME_OUTPUT_DIRECTORY <宿主 exe 所在目录>)
```

`airui-tool-sdk` 是仓库提供的 INTERFACE target：它只导出 `src/` 的 include
路径（为了 `pluginapi/airui_tool_abi.h`）与 `AIRUI_TOOL_BUILD=1`，不链接任何
AirUI 库。仓库外项目可以照抄上面三行，或手工加 include + 宏。

### 9.1 宿主如何发现插件

两个宿主用同一套规则，默认目录是 exe 同级的 `plugins\`：

| 优先级 | 来源 | 语义 |
|---|---|---|
| 1 | 宿主显式设置（服务端为内部 API） | 目录或单个 DLL 文件 |
| 2 | 环境变量 `AIRUI_TOOL_DLL` | 目录或单个 DLL 文件；相对路径按 exe 目录解析 |
| 3 | `<exe 目录>\plugins` | 目录不存在时**零日志零装载**，宿主行为与没装插件一致 |

扫描范围是目标目录本身的 `*.dll` 加**一层**子目录里的 `*.dll`；更深层不再
递归（依赖 DLL 应放插件自己的子目录，由插件自行保证加载路径）。文件名不
参与语义判断，一切以 DLL 里的 manifest 为准。

仓库里的样例：

| target | 声明 | 用途 |
|---|---|---|
| `tool-hello` | `["ui"]` / `lazy` | 前台小工具；`test_tool_abi` 的主用例 |
| `tool-beacon` | `["service"]` / `eager` | 后台常驻；验证 eager 即 create、UI 上下文被拒 |
| `tool-abi2` | `abi() = 2` | 故意不匹配，验证宿主拒绝且不崩 |
| `tool-dual` | `ui` lazy + `service` eager | 同一 DLL 两个独立实例；双上下文样例 |

四个 target 由**同一份源码** `samples/tool-hello/tool_hello.cpp` 通过
`AIRUI_TOOL_SAMPLE=1/2/3/4` 生成，避免样例之间漂移。

---

## 10. 本地自检

- `test_tool_registry`（平台无关）：清单解析、`contexts` / `load.mode` 规则、
  注册表复合键与 `LastError`。Linux / macOS / Windows 都跑同一份。
- `test_tool_abi`（Windows）：真 DLL、真 `LoadLibraryW`、真 PE 预检；
  覆盖上下文过滤、ABI 不符、位数不符、缺能力、lazy 延迟实例化、软卸载，
  以及 `tool-dual` 的双实例不串用。
- `test_collector_host`（Windows）：后台宿主的目录扫描（含一层子目录）、
  `AIRUI_TOOL_DLL` 目录/单文件覆盖、显式路径优先级、默认目录缺失零日志、
  eager 启动即 create、`Stop()` 释放实例。
- `scripts/check-tool-abi.sh`（无 SDK）：ABI 头只依赖 `<stddef.h>` /
  `<stdint.h>`，C99 与 C++17 都能编译，宿主侧 toolbox 源文件平台无关。
  该脚本在 CI 的 `airui-core` 作业里执行。

```bash
cmake --build build --config Release --target tool-hello test_tool_abi
./build/Release/test_tool_abi.exe
bash scripts/check-tool-abi.sh
```

---

## 11. 常见拒绝原因（对照表）

| 现象 / 日志 | 原因 | 处理 |
|---|---|---|
| 架构不匹配（插件 0x…，宿主 0x…） | 位数不同 | 换同位数 DLL |
| ABI 不匹配（插件 N，宿主 M） | 头文件版本不同 | 用当前 `airui_tool_abi.h` 重建 |
| 缺少导出符号 airui_tool_… | 没定义 `AIRUI_TOOL_BUILD` 或漏了符号 | 见 §2 |
| manifest 第 N 字节: … | JSON 语法或必填项错误 | 对照 §3 |
| service 上下文不接受 lazy | 后台声明了 `lazy` | 改为 `eager`（或省略） |
| 缺少宿主能力: toast | `requires` 超出宿主 caps | 去掉或降级该上下文 |
| 未声明 service 上下文 | 插件没声明该上下文 | 在 `contexts` 里补上 |
| create() 返回空 | 插件初始化失败 | 查 `[tool]` 日志与插件自身 |
