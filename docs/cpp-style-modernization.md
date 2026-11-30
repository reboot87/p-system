# C++ 风格现代化计划

> 背景：代码评审指出「实现风格偏 C，而不是 C++」。仓库此前的约定只覆盖
> 分层、命名、平台隔离（`AGENTS.md` §4.1），没有把「哪些地方可以是 C，
> 哪些必须用现代 C++」写死。本文件补齐这条约束，并给出分批整改清单。
>
> 基线：2026-11-30，`main` @ `1f0cb1a` 之后。批次数、验证命令与
> `AGENTS.md` §3 的门禁清单保持一致。

---

## 1. 判定原则

### 1.1 C 是契约，不是实现默认

以下位置**保留 C 形状**，不属于风格债务：

| 位置 | 原因 |
|---|---|
| `src/pluginapi/airui_tool_abi.h`、`airui_plugin_abi.h` | 跨 DLL 的 C ABI，必须 C99 可编译 |
| `src/airui/platform/skia/airui/SkiaPluginAbi.h` | Skia 插件的 C 函数表 |
| Win32 API 调用与 `WNDPROC` / `SUBCLASSPROC` | 系统契约，桥接必须写在 `.cpp` |
| `tools/diagnostics/*.c` | 独立诊断工具，刻意 C99 |
| SQL 字符串里的 `NOT NULL` | SQL 语法，不是 C 宏 |
| core 的 `Paint*` 自由函数 | 文档化的 Bridge 设计（`design-patterns.md` §2.1），像素金样与三平台测试依赖它 |

### 1.2 其余 C++ 代码默认现代 C++17

- **行为封装进类**：一个模块的「状态 + 操作」用 `class`，不要散成
  「自由函数 + 公开字段结构体」。被动数据（纯值、无不变式）仍可用
  `struct`（C++ Core Guidelines C.2）。
- **资源用 RAII**：`std::unique_ptr` / `std::make_unique`，禁止裸
  `new` / `delete`（跨消息边界移交所有权时用 `release()` 显式表达）。
- **字符串用 `std::wstring` / `std::string`**：不再用固定 `wchar_t[]` +
  `swprintf_s` / `wcscpy` / `wsprintf` 拼日志与路径。
- **空指针用 `nullptr`**；类型别名用 `using`；新枚举用 `enum class`。
- **只在边界做转换**：平台句柄、C ABI 指针、消息 `LPARAM` 的转换集中在
  边界函数里，业务代码拿强类型。

### 1.3 不在本计划内

- 不把 core 的 `Paint*` 自由函数改写成控件类（会动像素金样与 HAL 契约）。
- 不改成跨 DLL 的 C++ 对象/STL 边界（违反插件 ABI 约束）。
- 不做全仓一次性 `clang-format` 重排（历史欠账，会淹没真实改动）。
- 不改公开头「零平台 token」与 `check-core-clean` / 公开头门禁。

---

## 2. 审计基线（2026-11-30，文本匹配，排除 `third_party/`）

| 目录 | 文件 | `NULL` | `typedef` | 裸 `enum` | 裸 `new` | 裸 `delete` | C 字符串函数 |
|---|---:|---:|---:|---:|---:|---:|---:|
| `src/airui/core` | 57 | 0 | 0 | 0 | 0 | 0 | 3 |
| `src/airui/platform/win32` | 46 | 0 | 0 | 3 | 2 | 2 | 10 |
| `src/airui/platform/skia` | 9 | 0 | 5 | 0 | 7 | 7 | 2 |
| `src/core` | 15 | 5 | 0 | 2 | 0 | 0 | 11 |
| `src/pages` | 7 | 0 | 0 | 2 | 0 | 0 | 4 |
| `src/gallery` | 4 | 0 | 0 | 3 | 0 | 0 | 2 |
| `src/toolbox` | 10 | 0 | 0 | 0 | 0 | 0 | 0 |
| `tests` + `tests/skia_contract` | 39 | 0 | 1 | 7 | 4 | 0 | 0 |
| `tools/diagnostics` | 8 | 0 | 0 | 0 | 0 | 0 | 4 |
| `src/pluginapi` | 2 | 3 | 25 | 0 | 0 | 0 | 0 |

读数说明：

- `src/pluginapi` 的 `NULL` / `typedef`、`src/core` 的 5 处 `NULL` 全是
  契约或 SQL（见 §1.1），**不是债务**。
- Skia 的 5 处 `typedef` 全在 `SkiaPluginAbi.h`（C 函数表），同样豁免。
- 真正的债务集中在：字符串格式化（约 36 处）、Skia 帧池的裸
  `new/delete`（有意池化，但要收进 RAII 对象）、少量裸 `enum`、
  以及「自由函数 + 结构体」的模块 API。

---

## 3. 分批计划

### B1 语言层与所有权（零行为变化）— 已完成（2026-11-30）

- `std::unique_ptr<T>(new T(...))` / `.reset(new T(...))` /
  `emplace_back(new T(...))` → `std::make_unique<T>(...)`：
  `ToolLoader`、`CollectorPluginHost`、`Canvas`、`Shell`、`DeclarativeJson`、
  `SkiaSurface`、`PaintProviders`、`gallery/main`。
- `App::RefreshWorker` 的 `RefreshResult` 改为 `unique_ptr`，成功
  `PostMessage` 后 `release()`，失败/退出自动回收。
- `NULL` → `nullptr`：`tests/test_ui.cpp`、`tools/diagnostics/*.cpp`、
  `scripts/probe_cjk.cpp`，以及两处注释。SQL 与 ABI 头未动。
- `ToolCatalog` 从「自由函数 + 外部快照」改为类：`Rebuild` / `Groups` /
  `Find` 内聚，调用方不再自己拼排序规则。
- 验证：x64 全量构建、`ctest` 34/34、x86 `airecord` + `test_tool_registry`、
  core-clean 57/0、公共头 45/228。

### B2 字符串与缓冲区（零行为变化）— 已完成（2026-11-30）

目标：把「固定 `wchar_t[]` + `swprintf_s` / `wcscpy_s` / `wsprintfW`」
改为 `std::wstring`。

- `src/core/Format.{h,cpp}` 新增 `fmt::Format` / `fmt::FormatV`：先问一次
  长度、再按精确大小分配，返回 `std::wstring`，调用点不再自己算缓冲区。
- 迁移点：`src/core/Format.cpp`（自身）、`Database.cpp`、`SysInfo.cpp`、
  `App.cpp`、`src/pages/ClipsPage.cpp`、`ConfigPage.cpp`、
  `src/airui/platform/win32/Accessibility.cpp`（`wostringstream` +
  `setw/setfill`）、`TestShell.cpp`、`src/gallery/GalleryDraw.cpp`
  （`wostringstream` 与 `std::to_wstring`）。
- 日志路径（`wcscat_s`）统一改 `std::wstring` + `+`：`Gfx.cpp`、
  `PaintFrame.cpp`、`Shell.cpp`、`Widgets.cpp`、`SkiaPainter.cpp`。
  `PaintProviders.cpp` 的 `wsprintfW` / `_snwprintf_s` 同样改为
  `std::wstring` 拼接或 `wostringstream`（ABI 诊断保留原字段与十六进制）。
- 验收：x64 全量构建、`ctest` 34/34、x86 `airecord` +
  `test_tool_registry`、core-clean 57/0、公共头 45/228。
  格式化语义仍走 MSVC 宽字符 printf（`_vscwprintf` / `_vsnwprintf_s`），
  日志字段顺序与分隔符未变。

### B3 生命周期与池化（低风险，需针对性测试）— 已完成（2026-11-30）

- Skia 帧池：`SkiaSurface.cpp` 的 `FrameSlot[]` + 自由函数改为
  `FramePool` 类（`Acquire` / `Release`，槽位持有 `std::unique_ptr<SkiaFrame>`）。
  池本身是函数内 `static FramePool*`，**刻意不析构**：`SkiaFrame` 析构会
  `Present()`，进程退出时 GDI/Skia 可能已拆解。跨 C ABI 的离屏帧仍由
  `Release` 的兜底 `delete` 回收（宿主只拿到 C 函数表，无法传走
  `unique_ptr`）。
- `SkiaPainter` 构造函数里最后一处 `unique_ptr<Impl>(new Impl(...))`
  改为 `std::make_unique`。
- Skia 的进程级单例（`SharedFaces` / `Calibration` / `TextCache` /
  `DashEffect`）保留 `new`，并在注释里写明「刻意不析构：静态析构会在
  DLL 卸载期间调用已拆解的 Skia 代码」。
- `Controls.cpp` 的 `BtnState*` 从 `SetPropW` 移到
  `ButtonStates`（`unordered_map<HWND, unique_ptr<BtnState>>`）：
  `AttachButton` 插入、`WM_NCDESTROY` / `DetachButton` 统一 `erase`，
  所有权只有一个释放点。
- **保留**：`Accessibility.cpp` 的 `delete this` 是 COM 引用计数契约；
  `App.cpp` 的 `release()` 是跨线程消息所有权移交。
- 验收：x64 全量构建、`ctest` 34/34、x86 `airecord` +
  `test_tool_registry` + 两个 Skia 语法目标、core-clean 57/0、
  公共头 45/228。

### B4 模块 API 形状（按模块，先易后难）— 已完成（2026-11-30）

- `ToolManifest`：`ParseLoad` / `ParseRequires` / `ParseContextDecl` /
  `ParseContexts` / `ParseNav` 五个自由函数收进匿名命名空间的 `Parser`
  类，`Parser::Parse` 承载主循环，`ToolManifest::Parse` 变为薄包装。
  对外契约、错误字符串与字段处理都未变。
- `src/toolbox` 其余模块已按类组织；新增模块照 `ToolCatalog` 写。
- `src/ipc` / `src/agent` / `src/pages`：评估后保留现状。`ipc` 是无状态
  协议工具（`EscapeField` / 帧编码 / 管道名），`PipeClient` / `PipeServer`
  已经是类，硬加一层没有收益；`agent` / `pages` 的入口本就是类方法。
  只改行为内聚，不动消息/协议。
- **例外**：core `Paint*` 保持自由函数（§1.1）。
- 验收：x64 全量构建、`ctest` 34/34、x86 `airecord` +
  `test_tool_registry`、core-clean 57/0、公共头 45/228。

### B5 枚举与别名（公开 API 需兼容迁移）— 已完成（2026-11-30）

- 非 ABI 的裸 `enum` → `enum class`：
  - `a11y::Role` / `a11y::State`（`Accessibility.h`）：枚举名保留，数值
    （原生角色 id、状态位）逐位不变；`State` 显式 `: unsigned`，位测试与
    掩码更新在 `Accessibility.cpp` 边界各做一次 `static_cast`。
  - `DrawCall::Type`（`DrawCall.h`）：`ToString` 的 `%d` 改
    `static_cast<int>`；`Canvas.cpp` / `TestShell.h` / `test_draw_calls.cpp`
    调用点改为 `DrawCall::Type::X`。
  - `gallery::ComponentLayout::Type`（`GalleryDraw.h`）与
    `gallery::Item::Kind`（`main.cpp`）：前者只有一个 `Card` 取值，后者
    是画廊的组件标签；调用点全部加 `Type::` / `Kind::` 限定。
  - 测试内部的 `Op::Type`（`test_controls_core.cpp`）同步。
- `ClipsPage.h` 的 `HotId` 是「基址 + 偏移」的整数空间，改为私有
  `static constexpr int` 常量；不再用裸 enum 表达可运算的 id。
- `AgentHost.cpp` 的托盘菜单 `TrayCmd` 是交给 Win32 菜单 API 的命令 id，
  改为匿名命名空间的 `constexpr UINT`（仍走 `AppendMenuW` / `switch`）。
- 非 ABI 的 `typedef` → `using`：`tests/skia_contract/SkiaApiMock.h` 的
  `TCHAR` 替身。该文件其余 `SkColorType` / `SkAlphaType` / `Width` /
  `Slant` / `Style` / `SkPixelGeometry` 保持裸 enum，因为它们**镜像真实
  Skia 头**的定义形状，改成 `enum class` 会破坏 mock 与真库的一致性。
- **复查**：`src/` 下除 C ABI 头外已无裸 `enum`；`tests/` 仅
  `SkiaApiMock.h` 的 Skia 镜像枚举。
- 验收：x64 全量构建、`ctest` 34/34、两个 Skia 语法目标、x86
  `airecord` + 受影响测试目标、core-clean 57/0、公共头 45/228。
- 新代码禁止新增裸 `enum` / `typedef` / `NULL` / 固定缓冲格式化。

### B6 平台边界（长期）

- Win32 调用本身保持 C API；但每个边界函数只做「强类型 ↔ 原生句柄」
  转换，业务代码不出现 `HWND` / `HDC` 字面量（与 §5 平台层剥离同向）。
- 新增 Win32 消息处理时，桥接函数写在 `.cpp`，公开头保持默认约定
  （见 `AGENTS.md` 批次 14）。

---

## 4. 每批验收

与 `AGENTS.md` §3 一致：

- `cmake --build build --config Release` 退出 0；
- `ctest --test-dir build -C Release` 全绿（当前 34/34）；
- x86：`cmake --build build-x86 --config Release --target airecord`；
- `scripts/check-core-clean.ps1` PASSED；
- `scripts/check-public-headers-clean.ps1` PASSED；
- 涉及像素/控件外观的批次额外跑 `test_paint_compare` / `test_paint_frame`。

---

## 5. 新增代码的评审清单

- 这个模块的状态和行为是否在同一个类里？是否只是「自由函数 + struct」？
- 资源是否由 RAII 管理？有没有裸 `new/delete` 逃出构造函数/析构函数？
- 字符串是否用 `std::wstring/string`？有没有固定缓冲 + `swprintf_s`？
- 空指针是否 `nullptr`？类型别名是否 `using`？新枚举是否 `enum class`？
- 平台类型是否只出现在 `.cpp` / internal 头？公开头是否仍然零平台 token？
- 跨 DLL 的边界是否仍然是 POD / 整数 / `const char*`（不传 STL/虚表）？
