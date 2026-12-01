# AGENTS.md — 给 AI 编码代理的约束与约定

> 本文件约束**在本仓库中工作的所有 AI 代理**（含子代理）。它与
> `README.md`、`docs/build-conventions.md`、`docs/ROADMAP.md` 同源；
> 若与它们冲突，以那些文档为准，并及时修正本文件。
> 人类贡献者也可参考，但以 `README.md` 为入口。

---

## 0. 一分钟速览

- 项目：**AirUI**（自研 owner-draw 自绘 UI 框架，`src/airui/`）
  + **AireRecord**（剪贴板工具箱产品，`src/`、`examples/`、`tests/`）。
- 构建：**CMake + MSVC**。本地 VS2017 / CI VS2022。**禁止 MinGW / g++ 作为构建工具链**。
- 分层：`src/airui/core/`（平台无关）→ `src/airui/platform/win32/` 与
  `platform/skia/`（后端）→ `src/pages/`、`src/gallery/`、`examples/`、`tests/`（消费方）。
- 最高优先级约束：**公共头文件（含其 `#include` 传递闭包）不含任何平台
  相关类型 / API / 宏**，以及 **core 层零平台引用**。
  core 侧有 `scripts/check-core-clean.sh` / `.ps1`（文本门禁，CI 实跑）；
  公共头侧有 `scripts/check-public-headers-clean.sh` / `.ps1`（2026-11-26
  起 CI 实跑），**递归扫描公开头的 quoted include 闭包**，平台 token 命中
  即失败；豁免表 `scripts/public-headers-exempt.txt` 已清零（0 豁免）。
  另有 CMake 的 `check-public-headers` 只查**自包含**，两者互补（见 § 5.3 / § 5.5）。

---

## 1. 硬性边界（违反即回退）

### 1.1 core 层必须平台无关
- 目录：`src/airui/core/include/airui/`、`src/airui/core/src/`。
- **禁止**出现：`windows.h`、`HWND`、`HDC`、`HFONT`、`HBRUSH`、`HPEN`、
  `HMENU`、`HINSTANCE`、`HICON`、`HCURSOR`、`LRESULT`、`WPARAM`、`LPARAM`、
  `RECT`、`COLORREF`、`POINT`、`MSG`、`WM_*`、`DT_*`、`GetTickCount`、
  `GetSystemMetrics`、`CreateWindow*`、`DrawText*`、`SetTextColor` 等。
- **连注释和字符串字面量也不行**：门禁 `scripts/check-core-clean.ps1`
  按文本字面匹配，注释里写了 `Win32 RECT` 一样会失败（已在
  2026-11-26 的实际提交中踩到，必须改名或改描述）。
- 验证：`powershell -File scripts/check-core-clean.ps1` → 必须输出
  `check-core-clean: PASSED (<n> core files, 0 platform references)`。

### 1.2 公共头文件不得暴露平台相关物
- 目标：**页面作者 `#include "AirUi.h"` 后，看到的头文件里
  既没有 `<windows.h>`，也没有任何 Win32 类型 / 函数 / 宏名。**
- 这条比 1.1 更宽：1.1 只约束 `core/` 目录本身；1.2 约束任何
  **被 `AirUi.h` 传递包含的公开头**（包括 `platform/win32/airui/` 里
  被当作公开表面的那些）。
- 当前状态（2026-11-26 起）：**已达成**。`AirUi.h` 的 quoted include
  闭包里 0 个平台 token、0 个 `#include <windows.h>`；`platform/win32/internal/`
  下的私有头不再被任何公开头传递包含。
- 允许在**私有实现侧**出现：`*_impl/`、`src/airui/platform/<backend>/src/`、
  `src/airui/platform/win32/internal/`、以及 `.cpp` 里；但私有头**不得**
  从 `AirUi.h` 或任何公开头被 include。
- Win32 类型仅允许以**不透明 `void*`** 穿过公开边界
  （`airui/types.h` 的 `WindowHandle` / `DeviceContextHandle` / `FontHandle`
  / `BitmapHandle` / `DrawObjectHandle` / `InstanceHandle` / `IconHandle` /
  `MenuHandle` / `CursorHandle` 等都是 `void*` 别名）。

### 1.3 公开 API 不得为平台特例开后门
- 不新增 `#ifdef _WIN32` 分支到公共头；差异全部落在后端实现。
- 新增公共类型必须先加到 `core/include/airui/types.h`（或 core 新头），
  并保持「与平台布局兼容、可逐字段复制」的既有契约
  （`types.h` 已有 `static_assert` 守住尺寸）。

---

## 2. 构建（唯一合法方式）

| 场景 | 命令 |
|---|---|
| 本地一键 | `build.bat`（产物在 `build-cmake\Release\`） |
| 手动配置 | `cmake -S . -B build -G "Visual Studio 17 2022" -A x64` |
| x86 对齐 CI | `cmake -S . -B build-x86 -G "Visual Studio 17 2022" -A Win32` |
| 增量构建 | `cmake --build build --config Release`（可加 `--target <名>`） |
| 测试 | `ctest --test-dir build -C Release` |

- 工具链：**只用 MSVC**。`g++` 仅限 `scripts/check-core-linux-smoke.sh`
  这类「平台无关核心」冒烟，不是构建方式。
- 改了 `CMakeLists.txt` 的 include 目录 / target 列表 / 文件集合，
  必须**重新 configure**，否则 vcxproj 不会刷新（踩过：exe 不重建）。
- 本机安装 `C:\Program Files\AireRecord\airecord.exe` 会通过服务
  watchdog 拉起并抢占 UI 单实例；**验证新构建前**先
  `Stop-Service AireRecord` + 结束所有 `airecord`/`airecordd` 进程。
- `LNK1104: 无法打开 build\Release\airecord.exe` = 该 exe 正在运行，
  停进程再链。

---

## 3. 必跑门禁（提交前全绿，CI 也会跑）

| 门禁 | 命令 | 通过判据 |
|---|---|---|
| core 零平台引用 | `powershell -File scripts/check-core-clean.ps1` | `PASSED (<n> core files, 0 platform references)` |
| 公共头零平台引用 | `powershell -File scripts/check-public-headers-clean.ps1`（或 `bash scripts/check-public-headers-clean.sh`） | `PASSED (45 public headers checked, 0 exempt, ... 0 platform references)` |
| Skia Windows 分支语法（mock） | `cmake --build build --config Release --target airui_skia_mock_syntax` | 退出 0（MSVC + `AIRUI_SKIA_MOCK` 编译 3 个后端源文件） |
| Skia Windows 分支语法（真 Win32 路径） | `cmake --build build --config Release --target airui_skia_winport_syntax` | 退出 0（MSVC + `AIRUI_SKIA_MOCK` + `AIRUI_SKIA_MOCK_WINPORT`，只 mock Skia API，编译 3 个后端源文件含 `SkiaPlugin.cpp`） |
| 公共头自包含 | `cmake --build build --target check-public-headers` | 无 `Self-containment check FAILED` |
| 工具插件 ABI（无 SDK，仅 Linux/macOS） | `bash scripts/check-tool-abi.sh`（或 `cmake --build build --target check-tool-abi`） | `check-tool-abi: PASSED (...)` |
| 全量构建 | `cmake --build build --config Release` | 退出 0，无 `error`/`LNK` |
| 全部测试 | `ctest --test-dir build -C Release` | `100% tests passed`（当前 34/34） |
| x86 一致性 | `cmake --build build-x86 --config Release --target airecord airui_textbox_lab` | 退出 0 |

- CI **阻塞合并**的门禁只有三个 job：`full build (windows / VS2022 Win32)`、
  `airui-core (windows / VS2022)`、`airui-core (${{ matrix.os }})`（ubuntu / macOS）。
- `ASan (windows / VS2022, non-blocking)` 与 `Skia backend (windows / VS2022
  + vcpkg)` 均带 `continue-on-error: true`（`ci.yml:381`、`:440`），失败**不阻塞
  合并**，也不可作为「CI 已验证」的依据。脚本门禁（core-clean / 公共头自包含）
  由上述三个 job 内部真实调用。
- `airui-core (windows)` 里 `makensis failed (rc=1)` 是**已知的
  best-effort NSIS 步骤**（`continue-on-error`），作业仍为 success，
  不作为回归信号。

---

## 4. 代码与提交约定

### 4.1 源码风格
- 缩进 4 空格、LF 换行、UTF-8 无 BOM（`.editorconfig` 已定义，勿改）。
- 注释用**中文**写「为什么」，标识符用英文；不要写「显然如此」的废话注释。
- 沿用现有命名：`PascalCase` 类型 / `camelCase` 方法 / 平台层成员 `m_xxx`。
- **实现默认现代 C++17**：行为进类（被动数据才用 struct）、资源走 RAII
  （`make_unique` / 析构统一释放）、字符串用 `std::wstring/string`、
  `nullptr` / `using` / 新枚举 `enum class`。C 形状只允许留在 ABI 头、
  Win32 边界、`.c` 诊断工具与 SQL 文本里。完整判定、审计基线、分批
  清单见 `docs/cpp-style-modernization.md`；core 的 `Paint*` 自由函数是
  文档化的 Bridge 设计，不在此列。
- 不要引入新第三方依赖；不要动 `third_party/`。
- 自绘控件**禁止缓存调色板颜色**：`WM_PAINT` 里读 `Pal()` / `Mx()`，
  否则暗色切换与 DPI 变化会失效。新增自绘控件必须遵守。

### 4.2 改动范围
- 只改与任务直接相关的文件；顺手重构请单开一轮并先说明。
- **不要**动未跟踪文件（如仓库根的 `query`），也不要把它加进提交。
- `build*/`、`build-cmake/` 等产物目录已被 gitignore，勿手工 add。

### 4.3 提交
- 每个逻辑单元一个提交；**代码与 `docs/ROADMAP.md` 分开提交**（沿用
  本轮既有习惯：`<type>: <代码改动>` 与 `docs: ROADMAP 跟进<N> …`）。
- 提交信息用英文正文，说明「改了什么 / 为什么 / 实测了什么」；
  禁止写入未实测的数字与结论。
- 推送前先 `git status --short` 确认只有预期文件。

---

## 5. 平台层剥离（进行中的方向）

### 5.1 已定规则
- **对外头文件不能有平台相关的数据结构和 API**，包括类型、函数、宏。
- 句柄（`HWND`/`HDC`/`HFONT`/`HBITMAP`/`HICON`/`HINSTANCE`/`HBRUSH`/
  `HPEN`/`HGDIOBJ`/`HMENU`/`HCURSOR`）视为平台类型，不得出现在公开签名。
- 消息常量（`WM_*`）、绘制标志（`DT_*`）、控件通知（`LB_*`/`EN_*`/`BN_*`/
  `CB_*`/`EM_*`）、修饰键（`MK_*`）等宏同样不得出现在公开签名。
- 公开头必须自包含，且**不 include `<windows.h>`**。

### 5.2 架构
```
src/airui/core/include/airui/      ← 公开面（平台无关）
    types.h        Rect / Color / Point / Size / TextFormat(dt::*) /
                   平台中立句柄别名 / 消息字别名 / vkey::* / mb::*
    …语义类型（不透明句柄、消息常量、绘制项描述）在此新增
src/airui/core/src/                ← 公开面的实现（平台无关）

src/airui/platform/win32/airui/    ← Win32 后端的公开面（同样平台无关）
    AirUi.h Canvas.h Controls.h DrawCall.h Fonts.h Page.h Shell.h
    Widgets.h ThemeJson.h ThemeManager.h Responsive.h Accessibility.h
    PaintProviders.h …
src/airui/platform/win32/internal/ ← 私有实现（可出现 Win32 全部类型）
    CanvasPainter.h Components.h Controls.h Gfx.h GdiPainter.h
    OverlayWindow.h PaintFrame.h RaII.h TestShell.h Win32Window.h …
```
- 私有目录**不出现在**任何 target 的 `PUBLIC` include 中；
- `airui-win32` 的 PUBLIC include 只有 `platform/win32/airui` 与
  `core/include`：页面写 `#include "AirUi.h"`，写不到 `internal/`；
  `platform/win32` 只在后端、gallery 与白盒测试里以 PRIVATE 出现；
- 公开层内部存 `void*` / 自有 POD，转换只在私有实现处发生；
- `platform/win32/internal/*.h` 中只有 `Canvas.h` / `Page.h` / `Shell.h` /
  `Widgets.h` 是**转发头**（4 行，`#include "airui/XXX.h"`）。其余（`Controls.h` /
  `Components.h` / `Gfx.h` / `GdiPainter.h` / `CanvasPainter.h` / `PaintFrame.h` /
  `ObservableListBox.h` / `OverlayWindow.h` / `RaII.h` / `TestShell.h` /
  `Win32Window.h`）保留真实私有声明，不对外。它们不被任何公开头 include，
  因此不属于门禁检查范围。

### 5.3 现状基线（2026-11-29 传递闭包零平台 token，0 豁免）
**公开头及其 include 闭包已全部零平台痕迹，门禁 0 豁免**（45 个受检头：
core 27 + `win32/airui` 13 + `skia/airui` 5）。`scripts/public-headers-exempt.txt`
只剩注释，无豁免行。闭包覆盖 228 个文件、0 个平台 token。

**留在公开面（`win32/airui/`）的头**（自身与闭包都零平台 token）：
`AirUi.h`（总入口）、`Canvas.h`、`Controls.h`、`DrawCall.h`、`Fonts.h`、
`Page.h`、`Shell.h`、`ThemeJson.h`、`ThemeManager.h`、`Responsive.h`、
`Accessibility.h`、`PaintProviders.h`。

**`skia/airui/` 的 5 个头**（`SkiaApi.h` / `SkiaPainter.h` / `SkiaPluginAbi.h` /
`SkiaSurface.h` / `SkiaTypes.h`）同样零平台类型、零平台头：`SkiaSurface.h` 的
原生 surface 参数已从具体句柄类型改为 `void*`，由 `.cpp` 在边界处转换。
这些后端头仍用 `#ifdef _WIN32` 选择“是否存在原生 surface 路径”，
这是 API 可用性的选择，不含平台类型、不 include 平台头。

**移出公开面到 `platform/win32/internal/`**（私有头，门禁不检查）共 15 个：
- 批次 2：`GdiPainter.h` / `RaII.h` / `Win32Window.h` / `TestShell.h` /
  `OverlayWindow.h`
- 批次 5：`Canvas.h` / `CanvasPainter.h` / `Components.h` / `Controls.h` /
  `Gfx.h` / `ObservableListBox.h` / `Page.h` / `PaintFrame.h` / `Shell.h` /
  `Widgets.h`

其中 `Canvas.h` / `Page.h` / `Shell.h` / `Widgets.h` 在批次 6 被**重写为
平台无关的公开版**，同名 internal 头改成转发头（`#include "airui/XXX.h"`），
旧签名实现留在同名 `.cpp`。

**`Controls.h` 是例外**：公开版 `win32/airui/Controls.h` 是平台无关的，
但 `internal/Controls.h` 仍是 119 行的私有实现头（`SetEditMargins` /
`ClearEditText` / `MoveCaretToEnd` / `DrawButton` / `AttachButton` /
`DetachButton` / `IsButtonHover` / `IsButtonPressed` / `ButtonStyleOf` /
`hover::*` / `PaintDC` / `list::ItemFromPoint` / `DrawEmptyState` /
`ApplyDwmFrame` 等），不是转发头。早先文档写的“5 个全部转发”不准确，
此处按实测更正；它不被任何公开头 include，门禁不受影响。

**批次 6 引入的公开词汇（`core/include/airui/types.h`）**：
- 句柄别名（全是 `void*`）：`WindowHandle` / `DeviceContextHandle` /
  `FontHandle` / `BrushHandle` / `PenHandle` / `BitmapHandle` /
  `DrawObjectHandle` / `InstanceHandle` / `IconHandle` / `CursorHandle` /
  `MenuHandle`。
- 消息字别名：`MessageWParam` / `MessageLParam` / `MessageResult` /
  `SubclassId` / `SubclassRef` / `MessageId` / `VirtualKey` /
  `MessageBoxFlags`。
- 标志命名空间：`vkey::*`（虚拟键）、`mb::*`（消息框）、`dt::*`（文本标志）。
  **`dt::*` 的取值与 Win32 SDK 的 `um/winuser.h` 逐位对齐**——改这些常量前
  先查本机 SDK（`/c/Program Files (x86)/Windows Kits/10/Include/*/um/winuser.h`），
  不要凭记忆：`DT_RIGHT=0x2`、`DT_BOTTOM=0x8` 与「位序递增」的直觉不同，
  猜错会让 Skia 的 `Horizontal()` 把居中判成右对齐。
- 中立 POD：`Rect`（含 `Offset` / `Inflated` / `Intersect` / `Union` /
  `Contains` / `ContainsOpen`）/ `Point` / `Color` / `TextFormat` / `DateTime` /
  `DrawItemInfo` / `MeasureItemInfo` / `MessageInfo`。
- **命中测试边界（2026-12-02 实测复核）**：`Rect::Contains(Point)` 是**闭区间**
  `[left,right] x [top,bottom]`；`Rect::ContainsOpen(Point)` 是**半开**
  `[left,right) x [top,bottom)`。本文此前写「`Contains` 与原生 `PtInRect` 一致」
  是**错的**：2026-12-02 用 user32 P/Invoke 实测
  `PtInRect((0,0,10,10), (10,5))` / `(5,10)` / `(10,10)` 全部返回 `False`，
  即原生在右/下是**排他**的，`Contains` 比它宽 1px。现已统一为「自绘命中
  一律 `Contains`」：core 控件、`ShellCore::HitTestNav`、页面
  `arecord::detail::Hit`、导航 `NavBar::HitTest`、gallery `HitRect` 都走它，
  页面/画廊不再调原生判定（这会让右/下边界点击区较旧实现宽 1px，属本次
  有意的语义统一）。仍保留原生判定的只有 OS 边界：无障碍 `accHitTest`
  （系统传屏幕坐标、按系统语义回答）。**空/退化矩形必须由调用方用
  `!r.Empty() && r.Contains(p)` 拒绝**，因为原生对零面积矩形返回 false。
  `tests/test_core_layout.cpp` 的 `contains:` / `containsOpen:` 断言锁定语义，
  改语义必须同步改测试。

- **传递包含的坑**：清零一个公开头后，所有**依赖它传递提供平台类型**的
  `.cpp` 都会断链，必须在那些 `.cpp` 里显式 `#include <windows.h>`
  （如 `ThemeJson.cpp` / `Page.cpp` / `Gfx.cpp`）。**每清一个头都要 grep 一遍
  它的 includer 列表**。
- `Canvas.cpp` **已全部走 `IPainter`**（批次 11）：文件里 0 处 `gfx::` 调用
  （只剩说明性注释）。帧激活时 `Canvas::Painter()` 返回 `PaintFrame`，无帧时
  返回一个惰性创建的 `internal/GfxPainter`（`IPainter` → `gfx::*` 的薄适配器，
  保留 PS_DASH / `Ellipse` / `RoundRect` 的既有 GDI 语义，所以原生像素不变）。
  圆角虚线走 `IPainter::StrokeDashedRound`（批次 16）：该原语带半径，默认实现
  回落到方角 `StrokeDashed`；无帧 `GfxPainter` 仍调 `gfx::StrokeDashed(..., radius)`
  保持原生像素不变，`SkiaPainter` / `GdiPainter` / `PaintFrame` 各自覆盖，radius 0
  统一下回方角调用。
  `StatusTag` / `KbdChip` / `EmptyState` / `Pagination` / `Button` / `Checkbox` /
  `Radio` 仍走 core `Paint*` + `CanvasPainter`，而 `CanvasPainter` 反过来调
  `Canvas::*` → `Painter()`，不会递归回 `CanvasPainter`。
  **`GfxPainter` 与 `GdiPainter` 是两套 GDI 约定**（`RoundRect` 的 `+1`、`PS_DASH`
  虚线、`Ellipse` 圆点），不要为了“去重”合并，否则 `test_paint_compare` /
  `test_paint_frame` 的像素断言会变。
- **边界转换的位置**：`internal/CanvasPainter.h` 有 `ToRect` 的双向重载；
  各 `.cpp` 自己在平台边界做 `reinterpret_cast<HDC>` / `<HWND>` /
  `<HBITMAP>` / `<HFONT>`。**平台类型只允许出现在 `.cpp` 与 internal 头**。
- core 侧已落地：`types.h` 两条 `static_assert`（仅守 size，未守 `offsetof`
  / 字段类型）+ 平台中立别名 `WindowHandle` / `FontHandle` / `MessageWParam` /
  `MessageLParam` / `MessageResult` / `DateTime` / `Rect` / `Color` /
  `TextFormat` / `dt::*`。前 5 个已被 `Accessibility.h` / `Fonts.h` 使用；
  几何/颜色别名在 `DrawCall.h` / `ThemeJson.h` 使用。它们是清零公开头的
  公共词汇，优先复用而非各自定义。

### 5.4 推进顺序（全部完成）
已完成（一步一验证）：
- 批次 1 清零：`DrawCall` / `ThemeJson` / `Responsive`。
- 批次 2 移到 internal/：`GdiPainter` / `RaII` / `Win32Window` /
  `TestShell` / `OverlayWindow`。
- 批次 3 清零：`Accessibility`（句柄别名 + 边界转换）。
- 批次 4 清零：`Fonts`（`FontHandle`，连带 `Gfx` / `Controls` font 参数）。
- 批次 5：10 个 Win32 实现头整体移到 internal/——`Canvas` /
  `CanvasPainter` / `Components` / `Controls` / `Gfx` / `ObservableListBox` /
  `Page` / `PaintFrame` / `Shell` / `Widgets`；`AirUi.h` 注释清零、include
  改 `internal/` 路径，传递链不断（26 个文件的 include 同步更新）。
- 批次 6（2026-11-26，传递闭包门禁驱动）：把 `Canvas` / `Controls` /
  `Page` / `Shell` / `Widgets` **重写为平台无关的公开版**并提升回
  `platform/win32/airui/`；其中 `Canvas` / `Page` / `Shell` / `Widgets` 的
  internal 同名头改为转发头，`Controls` 的 internal 头保留私有实现声明
  （见 §5.3）。`Gfx.h` 不提升（它是 GDI 原语），`gfx::OneLine` 迁到公开
  `DrawCall.h`；门禁从「只查文件自身」升级为「递归查 quoted include 闭包」。连带把消费层
  （`src/pages` / `src/gallery` / `examples` / `src/core` / `src/plugins`）
  全部改成中立类型。

**现状：公开头零豁免、闭包零平台 token、门禁全绿。** 批次 10 已把
`airui-win32` 的 PUBLIC include 收窄到 `platform/win32/airui`（父目录
`platform/win32` 转为 PRIVATE），公开头之间改为互引 `"Canvas.h"` 这类
同目录名，消费层全部改 `#include "AirUi.h"`（共 52 处 include + AirUi.h
1 处用法注释；core 头仍是 `"airui/types.h"` 形式）。内部头 `internal/*.h`
的 8 处 `"airui/XXX.h"` 保留，只有拿到 PRIVATE include 的后端 / 白盒测试 /
gallery 能编译它们；一条只带两个 PUBLIC 目录的探针里
`#include "internal/..."` 已经是 `C1083`。新增页面作者 API 头时必须保持
零平台 token，**且必须让 `AirUi.h` 的闭包仍然零平台 token**。

批次 11 之后，页面绘制入口 `Canvas` 只依赖 `IPainter`（core 的 `hal.h`），
不再直接调用 `gfx::*`。批次 12 把平台实现侧也收口：`Shell.cpp` /
`Controls.cpp` / `Widgets.cpp` / `OverlayWindow.cpp` 的 `gfx::*` 调用
全部改为 `Canvas` / `GfxPainter`，这 4 个文件加上 `Canvas.cpp` 现在都是
0 处 `gfx::` 绘制调用（只剩说明性注释）。生产代码里 `gfx::` 只出现在
`internal/GfxPainter.h`（`IPainter` → `gfx::*` 适配器，15 处）与页面用的
中立字符串工具 `gfx::OneLine`（`DrawCall.h` 公开声明）；`PaintFrame::Gfx*`
shim 保留，因为 `test_paint_frame` 仍直接验证 `gfx::*` 在帧激活时的路由。
外层复合件 `StatusTag` / `KbdChip` 没有改调 core 的 `Paint*` 版本（圆点
位置 / chip 宽度不同），而是由 `internal/ShellChrome.h` 用 `IPainter`
原语按旧几何重放，`test_paint_frame` 与 `gfx::*` 逐像素比对。

### 5.5 门禁升级（已实现，2026-11-27，批次 7 扩词表 + 三个入口）
- `scripts/check-public-headers-clean.sh` / `.ps1` **已存在并接入 CI**，
  且**已从「只查文件自身」升级为「递归查 include 闭包」**：
  - 入口：`core/include/airui/*.h` + `platform/win32/airui/*.h` +
    `platform/skia/airui/*.h`（45 个）；
  - 解析 `#include "..."`（**不展开 `<...>`**，系统头不算平台污染），
    用「当前头所在目录 / `core/include` / `platform/win32` / `platform/skia`」
    四个候选解析路径，队列 + 集合去重遍历闭包；
  - 对闭包里每个文件按文本扫描平台类型 / 函数 / 宏与 `windows.h`；
  - 失败输出 `FAIL <入口头> -> <被污染文件>:<行号>: <命中片段>`，
    最后一行汇总 `FAILED (n platform references across m files in public
    include closures)`；
  - 通过输出 `PASSED (45 public headers checked, 0 exempt, N files in
    closures, 0 platform references)`；
  - **0 入口不等于通过**：`checked == 0` 直接 FAILED（防止入口路径写错时
    门禁假绿）。`.sh` 版还修掉了 `set -e` 下 `[ ... ] && continue` 让脚本
    静默退出的问题，并在函数末尾显式 `return 0`。
  本地 target：`cmake --build build --target check-public-headers-clean`。
- **禁词表** `scripts/core-forbidden.regex`（core-clean 与公开头门禁共用）
  已从“少数几个词”扩到完整平台词汇：句柄（`HWND`/`HDC`/`HFONT`/…）、
  Windows 标量类型（`UINT`/`DWORD`/`BOOL`/`BYTE`/`WORD`/`LONG`/`SIZE`/…）、
  消息/绘制结构（`MSG`/`WNDPROC`/`PAINTSTRUCT`/`DRAWITEMSTRUCT`/
  `MEASUREITEMSTRUCT`/`CREATESTRUCT`/`MINMAXINFO`/`LOGFONT`/…）、
  宏命名空间（`WM_`/`DT_`/`LB_`/`EN_`/`BN_`/`CB_`/`EM_`/`MK_`/`SWP_`/`WS_`/
  `ES_`/`BS_`/`SS_`/`VK_`/`FW_`/`ROLE_SYSTEM_`/`HT*`）、平台技术名
  （`Win32`/`GDI`/`Gdi*`/`DWM`/`IAccessible`/`UIA`/`MSAA`/`Direct2D`/
  `DirectWrite`/`X11`/`Cocoa`）、COM 类型与加载器入口（`IUnknown`/
  `IDispatch`/`VARIANT`/`BSTR`/`GUID`/`CLSID`/`IID`/`GetProcAddress`/
  `dlsym`/`LoadLibrary`/…）、无障碍结构（`STATE_SYSTEM_*`/`OBJID_*`/
  `CHILDID_*`）以及 `POINTL`/`SIZEL`/`FILETIME`/`SYSTEMTIME`/
  `LARGE_INTEGER`/`TCHAR`/`LOGFONTA`/`*_PTR` 等，另有 Win32 函数名
  （`GetDC`/`SaveDC`/`PtInRect`/`TranslateMessage`/…）。**不收录**与本仓库
  自有无障碍 API 同名的项（`SetCapture` / `KillTimer` / `SetTimer` /
  `FillRect`），否则会把合法接口名判成平台泄漏。
- **换行符防护（2026-11-27）**：仓库 `core.autocrlf=true` 且原先没有
  `.gitattributes`，Windows 检出会把 `*.sh` 变成 CRLF（`bash` 直接报
  `set: -: invalid option`），也会让 `.sh` 门禁从正则里读到行尾 `\r`，
  导致模式几乎匹配不到任何东西而**假绿**。现已新增 `.gitattributes`
  （`*.sh` / `*.regex` 强制 `eol=lf`），两个 `.sh` 门禁用
  `tr -d '\r'` 读 `core-forbidden.regex`。自检方法：把正则转成 CRLF
  并往 core 头注入 `// probe: HWND`，`.sh` 门禁仍必须 FAILED。
- **Windows 分支语法门禁（2026-11-27）**：新增 CMake 对象库
  `airui_skia_mock_syntax`（仅 `WIN32 AND NOT AIRUI_WITH_SKIA`），用 MSVC
  把 `SkiaTypes.cpp` / `SkiaPainter.cpp` / `SkiaSurface.cpp` 按
  `AIRUI_SKIA_MOCK` 编译一遍，不链接、不发布。原因是 POSIX mock 门禁
  不进入 `_WIN32` 分支、真实 Skia job 又是可选且非阻塞，Windows 专有
  类型错误会两边都漏（本批次实际漏过一次 `HDC` 未定义）。该对象库属于
  默认 ALL，两个 Windows CI job 的 `cmake --build` 都会编译它。
- **真 Win32 路径语法门禁（2026-11-27，批次 9；2026-11-28 扩到插件）**：上述
  mock 门禁仍会**跳过**所有 `_WIN32 && !AIRUI_SKIA_MOCK` 块（GDI 字体校准、
  注册表 ClearType、`HDC` 呈现）。新增 `airui_skia_winport_syntax` 对象库，用
  `AIRUI_SKIA_MOCK` + `AIRUI_SKIA_MOCK_WINPORT` 只 mock Skia API、保留真
  `<windows.h>`，重编 `SkiaPainter.cpp` / `SkiaSurface.cpp`。它是模块级
  （`AIRUI_SKIA_MOCK_WINPORT` 隐含 `AIRUI_SKIA_MOCK`），且 `<windows.h>`
  必须早于 `SkiaApi.h`（mock 用 `_INC_WINDOWS` 判断是否提供 `LOGFONT`
  等替身）。自检：删掉 `SkiaSurface.cpp` 的 `<windows.h>` → 该目标报
  `C2065 DWORD/HKEY_CURRENT_USER`；删掉 `SkiaPainter.cpp` 的 → 报
  `C2065 HDC`；恢复后 x64/x86 都通过。同为默认 ALL。
  批次 15 又把 `SkiaPlugin.cpp` 加入该对象库（`src` 加入 include 目录以解析
  `pluginapi/...`）：它的 `_WIN32` 块用 `HDC` 走 warm-pool，正是真实 Skia
  CI 报 `C2061 HDC` 的地方，而上面两个文件都不覆盖它。自检：删掉它的
  `<windows.h>` → 该目标报 `C2061 HDC`，恢复后通过。
- **豁免表** `scripts/public-headers-exempt.txt` **已清零**（只剩注释行）；
  当前 45 个公开头全部受检、0 违规、0 豁免。豁免语义：入口整条闭包跳过
  检查——只加一行 basename 就等于放行一整条链，所以豁免是欠账不是常态，
  必须同步登记到 ADR / 工作日志并尽快清零。
  `platform/win32/internal/` 下的私有头不检查（不算公开面）。
- **门禁自检（改完门禁脚本必须做）**：往一个**被传递包含**的头里注入平台
  token（例如在 `core/include/airui/types.h` 末尾追加 `// probe: HWND`），
  确认门禁**失败**并打印出 `入口 -> 文件:行` 的链路，再还原并确认恢复通过。
  只在「自身文本」上验证过是不够的——那正是旧门禁漏掉污染的原因。
- 现有 `CMakeLists.txt` 的 `check-public-headers` 只做**自包含编译检查**
  （`#include` 单个头能否独立编译），与平台纯净门禁互补，别混淆。
- README / `build-conventions.md` 需在后续批次同步说明。

---

## 6. 验证纪律（本仓库反复踩坑的总结）

1. **先实测再写文档**：任何数字（行数、耗时、差异像素、PASS 数）都必须
   来自本次真实运行，禁止推断或复述旧数据。
2. **区分「我改了」与「我验证了」**：写完代码不等于通过；必须跑门禁并
   贴出真实输出。
3. **警惕陈旧产物**：`airecord.exe` 被占用会导致 `LNK1104` 而**构建成功
   字样仍不出现**；改完代码先确认目标 exe 的 mtime 更新，再谈行为。
4. **测试隔离**：验证前 `Stop-Service AireRecord` 并清理
   `airecord`/`airecordd`；否则服务 watchdog 拉起**已安装版本**，
   你测到的不是新构建。
5. **跨进程限制**（已实测）：
   - 合成键盘（`SendInput` / 裸 `WM_KEYDOWN`）**无法可靠**送达跨进程子窗口，
     依赖 `GetKeyState` 的 Ctrl/Shift 组合不可测；改用消息里携带的
     `wParam` 修饰位或菜单路径。
   - 合成 `WM_DPICHANGED` 不可投递（`PostMessage`/`SendMessage` 均失败），
     需用共享处理体的测试消息驱动；`lParam` 指针跨进程无效，传 0。
6. **中文文本传输风险**：脚本/源码中含中文时，本代理的生成过程曾多次混入乱码
   token。写入后**必须回读校验**（`Read` 或 `git diff`），发现乱码立即修正
   或回退，不得留在仓库。

---

## 7. 不要做的事

- 不要用 `g++`/MinGW 构建本项目。
- 不要在 `core/` 里 include `<windows.h>` 或提及 Win32 类型名（含注释）。
- 不要为“让编译通过”而删测试、改测试预期、放宽门禁脚本、或加 `#ifdef` 挡板。
- 不要把平台类型经由公开头泄漏给页面（包括 `typedef`、默认参数、模板实参）。
- 不要把公开头里的平台中立 `*Proc` 直接强转成系统回调注册：x86 的回调是
  `__stdcall`（被调方清栈），默认约定会漏清栈、栈指针逐次漂移，最终报成
  堆损坏（`0xC0000374`）。桥接写在 `.cpp`（见 § 8 批次 14）。
- 不要为了「让 `.cpp` 好写」而把平台类型塞回公开签名；边界转换写在 `.cpp` 里。
- 不要在公开头里写平台 token 的**注释**（core 门禁与闭包门禁都是文本匹配，
  注释里写 `DT_RIGHT`、`MSG` 一样会失败）。
- 不要在未确认基线与范围时一次性大改（本轮已因生成乱码返工多次）；
  大改动先列**文件清单 + 每处签名前后 + 转换点**，再落笔。
- 不要提交 `build*` 产物、临时探针源码、`query` 等未跟踪文件。
- 不要在提交信息里写“已验证”却未附实测输出。

---

## 8. 当前基线（2026-11-27 复核；HEAD 会前移，引用前先 `git log -1` 确认）

- 本批改动前的 `HEAD` = `7bf898b`（`fix: include the native device-context
  header in SkiaSurface.cpp`）。
- 标签（commit 指向，用 `git rev-parse <tag>^{commit}` 解析，annotated tag
  的 `show-ref` 对象号与 commit 号不同）：`pre-layered-api` = `d50e2c9`
  （平台层剥离前的基线）、`v0.9.0`、`v0.8`、`phase0-baseline`。
- 已交付第 1/2/3 项：TextBox 撤销/重做、maxLength/password 透出、
  高 DPI 动态适配 + 列表多选 + 分页（详见 `docs/ROADMAP.md` 跟进六~九）。
- 门禁状态：core-clean PASSED（57 文件 / 0 引用）、公共头纯净门禁 PASSED
  （**45 受检 / 0 豁免 / 闭包 228 文件 / 0 平台引用**，`.sh` 与 `.ps1` 两版
  一致）、公共头自包含 PASSED、两个 Skia 语法目标（`airui_skia_mock_syntax`
  与 `airui_skia_winport_syntax`）PASSED（x64 与 x86 都编过）、全量构建
  0 错误、ctest **34/34**。
- 批次 7（2026-11-27）：禁词表补齐 Windows 标量类型 / 结构 / 宏命名空间；
  门禁入口加入 `platform/skia/airui`（5 个头），并加“0 入口即失败”保护；
  `SkiaSurface.h` 的原生 surface 参数由具体句柄类型改为 `void*`；
  清掉 `types.h` / `UiText.h` / `Shell.h` / `Canvas.h` / `Widgets.h` /
  `Interaction.h` / `ControlsCoreClasses.h` / `Accessibility.h` / skia 头里的
  平台措辞与 `VK_*` / `ROLE_SYSTEM_*` 注释；`Rect::Contains` 统一为闭区间、
  新增 `ContainsOpen`，并由 `test_core_layout` 断言锁定。
- 批次 8（2026-11-27，跟进十一）：禁词表再加入技术名 / COM 类型 /
  加载器入口 / 无障碍结构 / `TCHAR` / `*_PTR` 等；清掉 core 与 win32/skia
  公开头里残留的 `Win32` / `GDI` / `IAccessible` / `UIA` / `GetProcAddress`
  / `dlsym` / `Gdi*` 注释，公开句柄别名 `GdiObjectHandle` 改名
  `DrawObjectHandle`；新增 `.gitattributes`（`*.sh` / `*.regex` 强制 LF）
  与 `.sh` 门禁的 `tr -d '\r'`，避免 CRLF 造成假绿；新增
  `airui_skia_mock_syntax` 对象库，让 Windows 构建用 MSVC 语法检查 Skia
  后端的 `_WIN32` 分支。
- 批次 9（2026-11-27，跟进十二）：修掉 `CMakeLists.txt` 行 632 / 787 /
  801 的 3 处 U+FFFD 乱码（全仓受跟踪文件已无 U+FFFD）；新增
  `airui_skia_winport_syntax` 对象库补上「真 Win32 路径」语法门禁
  （原 mock 门禁跳过 `_WIN32 && !AIRUI_SKIA_MOCK` 的 5 个块，只有可选
  非阻塞的 Skia job 覆盖）；`SkiaPainter.cpp` 的 `<windows.h>` 提到
  `SkiaApi.h` 之前（mock 依赖 `_INC_WINDOWS`）；`build-conventions.md`
  与 `remediation-plan.md` 的门禁清单同步（补公共头门禁与两个对象库，
  ctest 数字改 28/28）。
- 批次 10（2026-11-27，跟进十三）：PUBLIC include 收窄——`airui-win32` 的
  PUBLIC 只剩 `platform/win32/airui` + `core/include`，`platform/win32`
  转 PRIVATE；13 个 win32 公开头的 52 处 include（含 18 处公开头互引）与
  `AirUi.h` 里 1 处用法注释从 `airui/XXX.h` 改为同目录 `XXX.h`，core 头
  仍是 `airui/...`；`internal/*.h` 的 8 处保留（靠 PRIVATE 根解析）；
  `app-common` 改 PRIVATE `win32/airui`，gallery 与 4 个白盒测试补
  PRIVATE `platform/win32`。顺带修掉 x86 的
  `MessageResult`（`intptr_t`）绑定问题：x64 下它与 `LRESULT` 同型，
  x86 下不同型；`Shell::HandleMessage` 的两个 `LRESULT` 局部改
  `MessageResult`，`OverlayWindow::EventFn` 的 `LRESULT&` 改
  `MessageResult&`。
- 批次 11（2026-11-27，跟进十四）：`Canvas.cpp` 收口到 `IPainter`——
  `hal.h` 在 `Translate` 之后**追加** 6 个带默认实现的虚函数
  （`HLine` / `HLineDashed` / `VLine` / `Dot` / `ProgressBar` / `LineHeight`），
  默认实现分解成 `FillRect` / `FillRound`，与旧 `PaintFrame::Gfx*` 的语义一致；
  `AIRUI_PAINTER_IFACE_REV` 2→3，旧 DLL 会被宿主拒绝。新增
  `internal/GfxPainter.h` 作为无帧时的 GDI 适配器（内部仍调 `gfx::*`）；
  `PaintFrame` 只覆盖 `LineHeight`，`GdiPainter` 补 `HLineDashed` / `Dot` /
  `LineHeight`。`Canvas` 的 `Tag` / `PillRight` / `IconTile` / `KbdChipWidth`
  用 `MeasureText + FillRound + Text` 复刻原几何，`TextRow*` / `TextBlock` 显式
  传与原 `gfx` 相同的 `dt::*` 组合。`test_paint_frame.cpp` 新增第 6 节断言。
- 批次 12（2026-11-28，跟进十五）：`gfx::*` 收口完成。
  `Widgets.cpp` / `OverlayWindow.cpp` 各 1 处、`Controls.cpp` 23 处、
  `Shell.cpp` 34 处全部改为 `Canvas` / `GfxPainter`。`DrawButton` 改收
  `Fonts` + `FontRole`（调用方本来就传 `UiFonts().Get(FontRole::Button)`），
  外壳的状态胶囊 / 键位提示由 `internal/ShellChrome.h` 用 `IPainter` 原语
  按旧几何重放，`test_paint_frame` 与 `gfx::StatusTag` / `gfx::KbdChip`
  逐像素一致（含 chip 宽度）。`Controls.cpp` 的 2 处 `gfx::Brush` 保留：
  它们是 `PaintDC` 清后备缓冲的 GDI 画刷对象，不是绘制调用。
- 批次 13（2026-11-28，跟进十六）：跨后端圆角虚线。`IPainter` 末尾追加
  `StrokeDashedRound`（默认回落到方角 `StrokeDashed`），
  `AIRUI_PAINTER_IFACE_REV` 3→4；`Canvas::StrokeDashed` 统一走它，
  `GfxPainter` / `GdiPainter` / `SkiaPainter` / `PaintFrame` / `SkiaFrame` /
  插件转发 / `CanvasPainter` 各自覆盖，radius 0 保持原方角像素。
  `test_paint_frame` 新增 `RadiusProbe` 三条断言，原有原生逐像素断言保留。
- 批次 14（2026-11-28，跟进十七）：`test_app_smoke` 接入 ctest（29/29），
  并为无人值守启动新增 `--no-service`（`App::SetNoService`：不连管道、
  不提权安装服务，直接离线态）。**顺带修掉一个只在 x86 暴露的真 bug**：
  `Shell::WndProc` 与 `TextBoxProc` / `ListBoxProc` / `CustomProc` 在公开头里是
  平台中立的默认约定（`__cdecl`），却被强转成系统回调类型注册；x86 的系统
  回调是 `__stdcall`（被调方清栈），每条消息漏清 6 个参数的栈 → 栈指针逐次
  漂移 → `0xC0000374` 堆损坏，`airecord.exe` x86 启动即崩（x64 只有一种约定，
  所以一直正常）。修法是**公开头保持零平台 token，桥接写在 .cpp**：
  `Shell.h` 只加私有嵌套前置声明 `struct WndProcBridge;`（嵌套类可访问外层
  私有成员），`Shell.cpp` 里用 `LRESULT CALLBACK` 定义并转调 `Shell::WndProc`；
  `Widgets.cpp` 加 `*ProcBridge` 三个匿名命名空间薄桥接。**新增回调时必须
  照此办理，不要直接把公开头里的 `*Proc` 交给系统。** 另外：`HeapValidate`
  对 LFH 块不做校验，别拿它当"没损坏"的证据；用 x86 cdb 栈 + `uf`（看结尾
  是 `ret` 还是 `ret 18h`）判断调用约定问题。
- 批次 15（2026-11-28，跟进十八）：修跟进十七 CI 的两处失败。
  ① `check-public-headers-clean.sh` 的 `local -A` 在 macOS bash 3.2 上是硬
  错误（`invalid option`，退出 2），改成索引数组 + 线性查重；判定语义与去重
  键（`canonical` 绝对路径）都没变，**不要**再引入关联数组 / bash 4 语法。
  ② `SkiaPlugin.cpp` 的 `_WIN32` 分支用 `HDC` 却没有平台头，真实 Skia job
  报 `C2061`；补 `<windows.h>`（放在 AirUI 头之后，避免函数式宏改写声明），
  并把该 TU 加进 `airui_skia_winport_syntax`（目标补 `${CMAKE_SOURCE_DIR}/src`
  解析 `pluginapi/...`）。删掉 include 时该门禁必须报 `C2061 HDC`。
- 批次 16（2026-11-29，跟进十九）：Skia `TextBlock` 折行对齐。
  `SkiaPainter::TextBlock` 原按字符折行并强制 `maxLines`，而 Win32 路径交给
  `DrawText(DT_WORDBREAK | DT_END_ELLIPSIS)`——按词折行、忽略行数、按矩形裁剪。
  测试场景因此 GDI 画三行（末行被裁）、Skia 只画两行，`text block` 区域差异
  28.7%（ink 26.2%/20.2%）。改为按词折行（保留同一行内的空格、超长单词按字符
  断）、忽略 `maxLines`、按矩形 `clipRect`；复测 20.5%（ink 26.2%/26.2%，逐行
  墨量差 1px 级），整帧 4.0% / SSIM 0.9251。**给 `IPainter` 加文本布局时照
  `DrawText` 语义走，不要自己发明折行规则；`maxLines` 从来不是 Win32 侧的
  硬限制。**
- 批次 17（2026-11-29，跟进二十）：`IWindow` 增加 `OnPaint` 事件，core 新增
  平台无关的 `WindowLoop` / `IFrameSource`（第 4 项窗口宿主原型的可移植部分）。
  `WindowLoop` 泵 `IWindow`，把 `Invalidate()` 与后端 `OnPaint` 合并成一个
  脏位，每次泵最多开一帧（`BeginFrame` → 绘制回调 → `EndFrame`）；空客户区
  或 `BeginFrame` 返回空都跳过，且不调 `EndFrame`。`Win32Window` 实现
  `OnPaint`，宿主转发 `WM_PAINT` 时自动通知（`NotifyPaint`）。
  `test_window_loop` 用脚本化窗口 + `PaintRecorder` 帧源在三个平台断言契约；
  `test_window_loop_win32` 用真 `HWND`、真 `WM_PAINT`、`GdiPainter` + DIB
  跑通开帧/绘制/呈现并断言像素与 resize。**新增 `IWindow` 事件必须默认
  no-op**；公开头注释同样受门禁文本匹配（`WindowLoop.h` 里就不能写平台
  token），别把“只是注释”当豁免。
- 批次 18（2026-11-29，跟进二十一）：工具箱插件 v0.9 契约层。
  `src/pluginapi/airui_tool_abi.h`（`AIRUI_TOOL_ABI 1`，与绘制后端 ABI
  **互相独立**；v1 就写死 `AiruiContext` 与 `AiruiLoadMode` 两个维度）、
  平台无关的 `ToolManifest`（极简 JSON，未知字段跳过，拒绝 service+lazy /
  重复 context / 未知 requires）与 `ToolRegistry`（`(id, context)` 复合键、
  同键替换保位、`LastError`）、Windows `ToolLoader`（**PE `Machine` 预检在
  `LoadLibraryW` 之前**；5 符号 → abi 严格相等 → 清单 → contexts → caps →
  eager 即 create；lazy 由 `Dispatch` 触发；`DestroyAll` 只 destroy，**不
  `FreeLibrary`**）、一份源三种声明的样例（`tool-hello` ui/lazy、
  `tool-beacon` service/eager、`tool-abi2` abi=2 必被拒）、
  `test_tool_registry`（平台无关，84 断言）与 `test_tool_abi`（Windows 真
  DLL，67 断言，含 load-hook 证明前置失败没进 `LoadLibraryW`）、
  `scripts/check-tool-abi.sh`（头只允许 `<stddef.h>`/`<stdint.h>`，C99 +
  C++17）。**契约层不动 App 导航与 service 启动路径**；`check-tool-abi`
  target 只在 `NOT WIN32` 定义（Windows 用样例 DLL + `test_tool_abi` 覆盖）。
  工具 ABI 头与 toolbox 源码不在公开头门禁范围，改由该脚本约束 include。
  本批 ctest 从 31 增到 **33**；core-clean 仍 57 文件、公共头仍 45/228。
- 批次 19（2026-11-29，跟进二十二）：工具箱 v0.9 收尾。
  `CollectorPluginHost`（`src/toolbox/CollectorPluginHost.*`）扫描
  `<exe>\plugins` 或 `AIRUI_TOOL_DLL`（目录/单文件，显式 `SetDirectory`
  优先），含一层子目录，只 `Load(path, SERVICE)`；能力位只声明真实拥有的
  `log + alloc`；默认目录缺失时零日志零装载。`airecordd` 在
  `SERVICE_RUNNING` 之前 `Start()`、停止路径 `Stop()`（软卸载），并链接
  `airui-toolbox-win32`。样例加 `AIRUI_TOOL_SAMPLE=4` 的 `tool-dual`
  （ui lazy + service eager）；`ToolLoader::Instance(id, ctx)` 为只读访问器。
  新增 `airui-tool-sdk` INTERFACE（`src/` + `AIRUI_TOOL_BUILD=1`）与
  `test_collector_host`（Windows，36 断言）；`test_tool_abi` 增至 80 断言。
  **文档修正**：上下文过滤发生在 `LoadLibraryW` 之后（manifest 在 DLL 里），
  真实语义是「不 create、不进注册表」，只有 PE / ABI 预检失败才不加载 DLL。
  本批 ctest 从 33 增到 **34**；core-clean 仍 57 文件、公共头仍 45/228。
- 批次 20（2026-11-30，跟进二十三）：修自绘 TextBox 四角黑底。
  根因：`PaintSelf` 只填圆角内像素；TextBox 类背景为 null、
  `WM_ERASEBKGND` 返回 1，而父窗口带 `WS_CLIPCHILDREN` 会把子窗口整块
  从父绘制里排除——圆角外四个角的像素既没人画，又保留新建 DC 的内容。
  修法：`TextBox::SyncWindowRgn()` 用 `CreateRoundRectRgn(0,0,w+1,h+1,
  r*2,r*2)` 给控件设窗口形状（区域右/下边界排他，用 `w/h` 会裁掉整条
  右/下边框），四角归还父窗口；尺寸/半径变化才重设（`m_rgnW/H/R`），
  并在 `WM_SIZE` 与 `PaintSelf` 入口同步；形状变化后标脏父窗口对应矩形。
  另在 `PaintSelf` 先用边框色 `FillRect(frame, edge)` 铺满窗口形状再
  `FillRound`，消掉区域比描边圆弧大 1px 留下的内侧残点。
  `test_app_smoke` 增加 region 回归：启动 `--no-activate --no-service`
  （`--hidden` 不切页/不布局），投 `WM_KEYDOWN VK_F3` 切到 ClipsPage，
  断言 TextBox 的窗口形状为复杂区域、对角不在形状内、上/下/右在形状内；
  `CMakeLists.txt` 给该测试补 `gdi32`。**实测**：x64 全量 `BUILD=0`、
  `ctest` 34/34（含 `test_app_smoke`）；x86 `airecord` +
  `airui_textbox_lab` 退出 0；`check-core-clean` PASSED（57/0）、
  `check-public-headers-clean` PASSED（45 受检 / 0 豁免 / 228 文件）。
  负向自检：把 `SyncWindowRgn` 改成直接 return，`test_app_smoke` 立刻
  报 `TextBox region not rounded ... kind=0`，还原后通过。
- 批次 21（2026-11-30，跟进二十四）：工具箱 v1.0 第一刀——导航投影。
  新增平台无关 `src/toolbox/ToolCatalog.{h,cpp}`（`ToolCatalog` 类 +
  `ToolDescriptor` / `ToolNavGroup`）：只收 `ui`
  上下文、可用、显式声明 `nav.label` 的条目；组按组内最小 `order`
  （同序按标题）、组内按 `(order, id)` 排序，重复扫描结果一致。
  `ToolEntry` 增加 `navGroup/navLabel/navOrder`，装载器从 manifest 复制
  一次。本批**不接 App 导航**，`ToolCatalog` 目前只有测试调用。
  `test_tool_registry` 新增 15 条断言。**实测**：x64 全量 `BUILD=0`、
  `ctest` 34/34；x86 `test_tool_registry` PASS；core-clean 57/0、
  公共头 45/228 PASSED。
- 批次 22（2026-11-30）：C++ 风格现代化 B1（零行为变化）。
  按用户评审补 `docs/cpp-style-modernization.md`：C 只允许留在 ABI 头、
  Win32 边界、`.c` 诊断工具与 SQL 文本，其余默认现代 C++17；core 的
  `Paint*` 自由函数按既有 Bridge 设计保留。落地：`unique_ptr(new T)` /
  `reset(new T)` / `emplace_back(new T)` 改 `std::make_unique`
  （ToolLoader / CollectorPluginHost / Canvas / Shell / DeclarativeJson /
  SkiaSurface / PaintProviders / gallery）；`App::RefreshWorker` 的
  `RefreshResult` 改 `unique_ptr` + 成功投递后 `release()`；C++ 侧
  `NULL` 清零（SQL 与 ABI 头未动）；`ToolCatalog` 由自由函数改为类。
  **实测**：x64 全量 `BUILD=0`、`ctest` 34/34；x86 `airecord` +
  `test_tool_registry` 退出 0；core-clean 57/0、公共头 45/228 PASSED。
- 批次 23（2026-11-30）：C++ 风格现代化 B2（零行为变化）——字符串与缓冲。
  新增 `fmt::Format` / `fmt::FormatV`（`src/core/Format.{h,cpp}`，先量长度
  再精确分配，返回 `std::wstring`），把业务层固定缓冲 + `swprintf_s` 的调用
  迁走（`Format.cpp` / `Database.cpp` / `SysInfo.cpp` / `App.cpp` /
  `ClipsPage.cpp` / `ConfigPage.cpp`）；Win32 层的日期/时间与颜色格式改用
  `wostringstream` + `setw/setfill`（`Accessibility.cpp` / `TestShell.cpp`），
  画廊同步（`GalleryDraw.cpp`）；日志路径的 `wcscat_s` 改为 `std::wstring`
  拼接（`Gfx.cpp` / `PaintFrame.cpp` / `Shell.cpp` / `Widgets.cpp` /
  `SkiaPainter.cpp` / `PaintProviders.cpp`），ABI 诊断消息保留原字段与十六
  进制。格式化语义仍走 MSVC 宽字符 printf，日志字段顺序未变。
  **实测**：x64 全量 `BUILD=0`、`ctest` 34/34；x86 `airecord` +
  `test_tool_registry` 退出 0；core-clean 57/0、公共头 45/228 PASSED。
- 批次 24（2026-11-30）：C++ 风格现代化 B3（生命周期与池化）。
  `SkiaSurface.cpp` 的帧槽改为 `FramePool` 类（`Acquire` / `Release`，
  槽位持 `std::unique_ptr<SkiaFrame>`），池是函数内 `static FramePool*`，
  刻意不析构（SkiaFrame 析构会 `Present()`，退出阶段 GDI/Skia 可能已拆解）；
  跨 C ABI 的离屏帧仍由兜底 `delete` 回收。`SkiaPainter` 构造函数最后
  一处 `unique_ptr(new Impl)` 改 `make_unique`；`SharedFaces` /
  `Calibration` / `TextCache` / `DashEffect` 保留进程级 `new` 并注明
  「刻意不析构」。`Controls.cpp` 的 `BtnState` 从 `SetPropW` 改为
  `unordered_map<HWND, unique_ptr<BtnState>>`，`Attach` 插入、
  `WM_NCDESTROY`/`DetachButton` 统一 `erase`。
  **实测**：x64 全量 `BUILD=0`、`ctest` 34/34；x86 `airecord` +
  `test_tool_registry` + 两个 Skia 语法目标退出 0；core-clean 57/0、
  公共头 45/228 PASSED。
- 批次 25（2026-11-30）：C++ 风格现代化 B4（模块 API 形状）。
  `ToolManifest.cpp` 的 `ParseLoad` / `ParseRequires` / `ParseContextDecl` /
  `ParseContexts` / `ParseNav` 五个自由函数收进匿名命名空间的 `Parser`
  类，`Parser::Parse` 承载主循环，`ToolManifest::Parse` 变成薄包装；对外
  契约与错误文本不变。`src/ipc`（无状态协议工具）、`PipeClient` /
  `PipeServer`（已是类）、`src/agent` 与 `src/pages`（入口本就是类方法）
  评估后保留现状，不为「像 C++」硬加一层。
  **实测**：x64 全量 `BUILD=0`、`ctest` 34/34；x86 `airecord` +
  `test_tool_registry` 退出 0；core-clean 57/0、公共头 45/228 PASSED。
- 批次 26（2026-11-30）：C++ 风格现代化 B5（枚举与别名）。
  `a11y::Role` / `a11y::State` 改 `enum class`（数值逐位不变，`State`
  显式 `: unsigned`，位测试在 `Accessibility.cpp` 边界 `static_cast`）；
  `DrawCall::Type` 改 `enum class`（`ToString` 的 `%d` 加 cast，
  `Canvas.cpp` / `TestShell.h` / `test_draw_calls.cpp` 调用点同步）；
  gallery 的 `ComponentLayout::Type` 与 `Item::Kind` 改 `enum class`；
  `test_controls_core.cpp` 的 `Op::Type` 同步。`ClipsPage.h` 的 `HotId`
  改成私有 `static constexpr int`（它是基址 + 偏移的整数空间）；
  `AgentHost.cpp` 的托盘菜单命令 id 改成匿名命名空间 `constexpr UINT`。
  `SkiaApiMock.h` 的 `TCHAR` 替身改 `using`，其余 Skia 镜像枚举保持裸
  enum（必须与真实 Skia 头一致）。
  **复查**：`src/` 除 C ABI 头外已无裸 `enum`。
  **实测**：x64 全量 `BUILD=0`、`ctest` 34/34；两个 Skia 语法目标、
  x86 `airecord` + 受影响测试目标退出 0；core-clean 57/0、
  公共头 45/228 PASSED。
- 批次 27（2026-12-01，跟进二十五）：工具箱 v1.0 导航接入。
  新增通用宿主 `src/toolbox/PluginHost.{h,cpp}`（由 `CollectorPluginHost`
  泛化，构造接受 `AiruiContext`，默认 `AIRUI_CTX_SERVICE`；
  `CollectorPluginHost` 变为 `using` 别名，服务端与既有测试调用点不变；
  能力位仍只有 `log + alloc`，`SetToast` 后才追加 `TOAST`）。`App` 启动时用
  `PluginHost(AIRUI_CTX_UI)` 扫描 `<exe>\plugins`、`ToolCatalog::Rebuild`，
  把 manifest 声明的工具分组插在「功能模块」之后、「快捷操作」之前；导航 id
  从 `kToolNavBase = 2000` 起，点击走 `App::OpenToolPage` 打开 id `900` 的
  通用占位页 `src/pages/ToolPage.{h,cpp}`（展示 id / group / mode /
  commands）。已停在工具页再点另一个工具时只更新内容，不重复切页。插件
  `log()` 没有 `[tool] ` 前缀，App 的日志钩子按前缀补齐，避免双前缀。
  **实测**：x64 全量 `BUILD=0`、`ctest` 34/34；x86 `airecord` +
  `test_collector_host` + `test_tool_registry` 编译并 PASS；两个 Skia 语法
  目标 x64/x86 退出 0；core-clean PASSED（57/0）、公共头 PASSED
  （45 受检 / 0 豁免 / 228 文件 / 0 平台引用）；真机日志
  `[tool] ui plugins loaded=1`、`[tool] ui nav items=1`，service-only 被拒。
- 批次 28（2026-12-01，跟进二十六）：修「机器配置」页卡片被裁。
  旧的「左右交替」分栏把 9 张卡按 1/3/5/7/9 压进左列，左列底部 768、
  右列 812（内容区可视高只有 666：客户端 1064x764、96 DPI），第 9 张
  「功能模块（插件注册）」整张落在可视区外，页面又不响应滚轮；x=230 的
  白色连续段实测 `62-243 / 262-443 / 462-591 / 610-735`，第 9 张卡只在
  `755-763` 露出一条白边，等于画到了状态栏上。`ConfigPage::OnPaint` 改为
  **瀑布式分栏**（每张卡进当前较矮的一列，本机左 4 卡 / 右 5 卡，底部差
  44 px）并加 `PushClip(content)` / `PopClip`，卡片按 `m_scroll` 上移；新增
  `OnMouseWheel` / `ClampScroll` / `DrawScrollBar`（滚动条画在内容区右侧
  外边距，4 px 宽），`OnLayout` / `OnPaint` 记录 `m_viewH` / `m_contentH`；
  卡片区总高 752、滚动行程 86。
  框架侧 `IPage` 新增 `virtual bool OnMouseWheel(int delta, Point pt)`
  （默认 `false`，`pt` 内容区相对），`Shell::HandleMessage` 增加
  `WM_MOUSEWHEEL` 分支：`lParam` 先 `ScreenToClient`，指针不在 `m_content`
  就 `break`，页面吃下才重绘并 `return 0`，不吃仍走默认处理——其它页面与
  子控件行为不变。**实测**：滚动到底后左列「快捷键」卡底部 679、右列
  「功能模块」卡底部 723（内容区底 724），状态栏（y≥737）无覆盖；回顶后
  与初始帧逐 4 px 采样只差 15 像素（2 s 系统信息定时刷新所致）。x64 全量
  `BUILD=0`、`ctest` 34/34、x86 `airecord` + `airui_textbox_lab`、两个
  Skia 语法目标退出 0；core-clean 57/0、公共头 45/228 PASSED（`Page.h`
  是受检入口）。
- 批次 29（2026-12-01，跟进二十七）：机器配置页高 DPI 几何与滚动交互。
  core 新增平台中立 `Px(int design)` / `UiDpi()` /
  `SetMetrics(const Metrics&, int dpi)`（`Theme.h`）：`g_dpi` 默认 96，
  96 DPI 下 `Px()` 恒等，`Shell::ApplyDpiChange` 与 `core::ApplyDpi` 都改
  带 dpi 调用的重载。页面里的 96 DPI 设计值必须经 `Px()` 换算——字体随
  DPI 放大后，固定像素的行距 / 头高 / 图标块会把正文挤到相互裁切。
  `IPage::OnKey(int vkey)`（默认 `false`）由 `Shell` 的 `WM_KEYDOWN`
  路由（仅 `!m_modalActive` 时），页面吃下即失效内容区并 `return 0`；
  `WM_MOUSEWHEEL` 的命中门放宽到 `pt.x < m_content.right + 16`，让指针
  停在页面右侧外边距的滚动条上也能滚。`ConfigPage` 的
  `CardHeight` / `DrawInfoCard` / `DrawDarkToggle` / `DrawScrollBar` /
  顶部偏移 / 栏间距全部走 `Px()`；新增 `MaxScroll` / `SetScroll` /
  `ScrollThumbTo` / `HitScrollBar` / `OnKey` 与滑块拖动状态（复用
  `Page::SetCapture`，没有新增捕获框架）；滚轮步长 `Px(26)*3`（一格 120
  走三行，落点仍对齐行距）；`SetScroll` 失效内容区**再加右侧外边距**，
  否则滑块停在原位；离开页面把 `m_scroll` 归零并释放拖动捕获。
  **实测**：96 DPI 与改动前逐像素一致（x=230/300/700/1000 白色连续段
  完全相同；全分辨率差异 500 px 全在 2 秒刷新的 CPU/内存/磁盘进度条与
  百分比行）。144 DPI（`WM_USER+9000`，只换 DPI 不换窗口尺寸）日志
  `[cfg] dpi=144 content=336,80-1040,710 viewH=630 contentH=1128 gap=21
  card5=279 cards=9`：行距 39（96 DPI 26）、卡片高 276~279（96 DPI
  186）、栏间距 21（96 DPI 14），正文不再重叠。交互实测（x=230 白色段 /
  x=1054 滑块）：top 0、一格滚轮 78、两格 86（= MaxScroll）、回滚 8、
  Home 0、End 86、PageUp 0、PageDown 86（行程 86 小于一页 640，夹紧后
  直接到两端）、拖滑块到底 86、点轨道顶部 0、拖回顶部 0、指针停在右侧
  外边距滚轮 78、离开再进入 0；滑块 `59..644` ↔ `136..721`。
  **门禁**：x64 全量 `BUILD=0`、`ctest` 34/34、两个 Skia 语法目标退出 0、
  x86 `airecord` + `airui_textbox_lab` 退出 0、`check-core-clean` PASSED
  （57/0）、`check-public-headers-clean` PASSED（45 受检 / 0 豁免 /
  228 文件 / 0 平台引用）。
  **边界**：没有惯性滚动；`OnKey` 只在无模态框时路由，焦点在子控件
  （编辑框 / 列表）时键盘消息不经过页面；`OverviewPage` / `ToolPage` 仍
  硬编码 188 px 卡片与偏移，尚未做 `Px()` 换算（批次 30 已迁移）。
- 批次 30（2026-12-01，跟进二十八）：总览页 / 工具占位页高 DPI 几何。
  `OverviewPage` 的离线横幅（28）、卡片高（188）、三栏间距（24/12）、
  卡片内图标块 / 名称 / 描述 / 数字 / 入口偏移、动态标题与行高、行内图标块、
  标签与时间偏移全部走 `Px()`；`ToolPage` 的顶部 2、图标块 16-52、标题 /
  副标题、标签、信息行 78 + 行距 28、页脚 42/16 同样换算。装饰性 ±1 像素
  （选中描边环 `-1/+1`、`radius+1`）不换算，避免四舍五入后描边错位。
  顺带修掉一个 96 DPI 就存在的缺陷：`ToolPage` 卡片高 214 而 4 行信息占
  190，页脚 172..198 一直压住「可用命令」行；改为 244 后页脚 202..228，
  与信息行留 12 px 间距。
  **实测**：96 DPI 改动前 / 后全窗口逐像素比对——总览页 `diff=0`（含离开
  再回），工具页 `diff=29471`、bbox `(224,239)-(1048,304)`，只在旧页脚覆
  盖区到新卡片底边，4 行信息未重排。144 DPI 总览页墨迹带 `148-187` /
  `225-244` / `260-278` / `309-326` / `359-379`，工具页 4 行 `209-225` /
  `251-267` / `292-314` / `335-356` 与页脚 `397-414`，互不重叠。临时插桩
  已移除；换算期日志为 `[ov] dpi=96 ... cardW=285 cardH=188` /
  `dpi=144 ... cardW=222 cardH=282`、`[toolpage] cardH=244` / `cardH=366`。
  **门禁**：x64 全量 `BUILD=0`、`ctest` 34/34、两个 Skia 语法目标退出 0、
  x86 `airecord` + `airui_textbox_lab` 退出 0、`check-core-clean` PASSED
  （57/0）、`check-public-headers-clean` PASSED（45 受检 / 0 豁免 /
  228 文件 / 0 平台引用）、`check-public-headers` 自包含 PASSED。
  **边界**：总览页 144 DPI 下每栏只有 222 px，描述仍省略号截断——三栏不随
  DPI 重排是布局边界；`ClipsPage`（`FormH 194` / `kDetailW 300` /
  `kPagerH 76` 与各处偏移）仍写死 96 DPI，后续照此迁移。
- 批次 31（2026-12-01，跟进二十九）：修 ClipsPage 分页探针把灰底留在总览页。
  探针 `m_pagerProbe`（`Static`，id 1009）原本带 `WS_VISIBLE` 且在 `Relayout`
  里用 `SWP_SHOWWINDOW` 定位，`Static` 的 `WM_CTLCOLORSTATIC` 用 `Pal().bg`
  （`240,242,245`）铺满自己的矩形——在剪贴板页盖住分页条，切走后仍留下这块
  灰；父窗口 `WS_CLIPCHILDREN` 又让总览页画不到它。改为只 `WS_CHILD` + 纯定位
  （`SWP_NOZORDER | SWP_NOACTIVATE`）；隐藏子窗口的 `GetWindowRect` 照常可读，
  跨进程驱动取分页条矩形不受影响。**实测**：修前 总览↔剪贴板往返
  `diff=33048`、bbox `(236,648)-(721,715)`；修后 `diff=0`；探针
  `visible=False`、`rect=(664,786)-(1150,854)`（屏幕坐标）；15 条记录下分页条
  渲染出「‹ / 1 / 2-7 / … / 18 / ›」。**门禁**：x64 全量 `BUILD=0`、
  `ctest` 34/34、两个 Skia 语法目标退出 0、x86 `airecord` +
  `airui_textbox_lab` 退出 0、`check-core-clean` PASSED（57/0）、
  `check-public-headers-clean` PASSED（45 受检 / 0 豁免 / 228 文件 /
  0 平台引用）、`check-public-headers` 自包含 PASSED。
- 批次 32（2026-12-01，跟进三十）：Win32 后端矩形 / 颜色去平台化。
  `src/airui/platform/win32` 里框架自有的 `RECT` / `COLORREF` 改为 core 的
  `air::ui::Rect` / `Color`，Win32 类型只留在 OS/GDI 调用边界。改 18 个文件：
  `Canvas` / `Controls` / `Gfx` / `OverlayWindow` / `PaintFrame` / `Shell` /
  `TestShell` / `ThemeJson` / `Widgets`、`internal/` 的 `CanvasPainter` /
  `Controls` / `Gfx` / `GfxPainter` / `ObservableListBox` / `OverlayWindow` /
  `PaintFrame` / `TestShell`、`tests/test_paint_frame.cpp`。
  要点：`gfx::*` 接口直接收 `Rect` / `Color`（`Gfx.cpp` 内部 `ToNative(Rect)`
  一次字段复制）；`PaintFrame` 的 `TextOp` / `Gfx*` shim / `RecordText` 改中立
  类型，`ReplayText` 在 `SetTextColor` / `DrawTextW` 处转回；`DrawButton` /
  `DrawEmptyState` / `PaintDC::client()/update()` 改 `Rect`，构造时转换
  `GetClientRect` 与 `PAINTSTRUCT.rcPaint`；`OverlayWindow::Create` / `Move`
  收 `Rect`；`TestShell` 虚拟窗口矩形改 `Rect`；`ThemeJson::ColorToHex` 走
  `ColorR/G/B`。`DrawItemInfo::rcItem` 本来就是 `Rect`，`Widgets.cpp` 直接
  透传。`GetClientRect` / `rcPaint` / `WM_NCCALCSIZE` / `LB_GETITEMRECT` /
  `DrawTextW` 输出矩形等临时结构保留 `RECT`，在调用点转换。
  **实测计数**（`git grep -o`，含注释）：`src` 内 `RECT` 191→108、
  `COLORREF` 106→9；`platform/win32` 内 `RECT` 180→97、`COLORREF` 106→9。
  剩余 9 处 `COLORREF` 全在 GDI 边界或说明性注释。**实测像素**：强制
  `--paint-backend=gdi`、客户区 1120x780，总览 / 剪贴板 / 切回总览 /
  144 DPI 后回 96 DPI 全部 `diff=0`；机器配置页 `diff=121`，bbox
  `(382,414)-(400,424)` 落在 2 秒刷新的进度条区域，同一二进制连续两次抓该页
  自身也有 `diff=337`，属动态数据。**门禁**：x64 全量 `BUILD=0`、`ctest` 34/34、
  两个 Skia 语法目标退出 0、`check-public-headers` 自包含 PASSED、x86
  `airecord` + `airui_textbox_lab` 退出 0、`check-core-clean` PASSED（57/0）、
  `check-public-headers-clean` PASSED（45 受检 / 0 豁免 / 228 文件 /
  0 平台引用）。范围外：`src/core/App.cpp`、`src/gallery/main.cpp`、
  `src/pages/NeutralWin32.h`。
- 批次 33（2026-12-02，跟进三十一）：检查去平台化残留 + 统一命中边界。
  上一轮的 11 处范围外 `RECT` / `COLORREF` 逐一核查后确认全是 OS 边界
  （`App.cpp:769` 的 `MONITORINFO.rcWork`、`:802` 的 `GetWindowRect` 输出、
  gallery 与 `NeutralWin32.h` 的适配器 / 临时量），不属框架自有结构，未改。
  顺带发现三处文档（`AGENTS.md`、`types.h` 注释、`test_core_layout.cpp`
  注释）写着「`Contains` 与原生 `PtInRect` 一致」是错的：实测
  `PtInRect((0,0,10,10),(10,5))` / `(5,10)` / `(10,10)` 均为 `False`，
  原生右/下排他，`Contains` 宽 1px。统一为「自绘命中一律 `Contains`」：
  改 `NeutralWin32.h` 的 `Hit`（并改用 `Rect::Inflated` / `Offset`，删掉
  三个原生适配器）、gallery 的 `HitRect`（删本地适配器）、
  `Controls.cpp` 的 `NavBar::HitTest`（删 `ToRect`）、`Widgets.cpp` 的按钮
  松手判定；空矩形统一 `!r.Empty() && r.Contains(p)`。无障碍的
  `accHitTest` 仍用原生判定（系统传屏幕坐标、按系统语义回答）。**实测**：
  导航项右边界 200，改动后 `x=200` 命中、`x=201/202` 不命中（`PtInRect`
  下 200 必不命中）；96 DPI 五张静态帧 `diff=0`，机器配置页差异是 5 条
  11~12 行高的数值文字带（214-225 / 362-372 / 414-424 / 510-520 /
  588-598），侧栏 / 标题 / 状态栏差异 0，同二进制自比也出现同样的带。
  **门禁**：x64 全量 `BUILD=0`、ctest 34/34、两个 Skia 语法目标退出 0、
  `check-public-headers` 自包含 PASSED、x86 `airecord` +
  `airui_textbox_lab` 退出 0、`check-core-clean` PASSED（57/0）、
  `check-public-headers-clean` PASSED（45 受检 / 0 豁免 / 228 文件 /
  0 平台引用）。
- 批次 34（2026-12-02，跟进三十二）：档 1 四个小项。
  ① `Steps::StepAt` 的相邻格由闭区间改 `ContainsOpen`（`[left,right)`）：
  `Rect(0,0,400,80)` / `unit=8` 探针下 `x=135` 命中第 0 格、`x=136` 命中
  第 1 格，`test_framework_extra` 147 条断言通过。
  ② `ClipsPage` 的固定像素全部改 `Px()`（横幅 / 工具条 / 分栏 / 表单卡 /
  分页条 / 行内偏移；`DrawDetailPanel` 的标签矩形改由 `DetailNoteBox()`
  派生）。96 DPI 与改前重建只差 `x=358-364` 的相对时间数字，遮掉
  `x=340-380` 后整帧 `diff=0`；144 DPI 下各块互不重叠。
  ③ 分页容量改由 `UpdatePageSize()` 按列表高度算（预留 3 条分组头，
  夹紧 1..40，统一容量保住 `(page-1)*pageSize`）；`RebuildListForDpi()`
  原先调 `ApplyPage(keepPage)` 会被「页号未变」早退、等于空操作，现改为
  `SliceRowsForPage()+FillList()`（Reset + N×AddItem + 恢复选中抽成
  `FillList()`）。170 条记录实测：96 DPI 1120x780 → ListBox 566x552、
  行高 64 → 7 条/25 页、末卡 y=603（列表底 644）；900x640 → 5 条/34 页；
  表单展开 → 470 高 5 条；144 DPI 1.5× → 行距 96、6 条/29 页。
  ④ 导航布局去重：core 新增平台无关 `NavLayoutStyle` / `NavLayoutGroup` /
  `NavLayout` / `ComputeNavLayout()`，`CompactNavStyle()`（10/8/14/8/24/6）
  与 `RoomyNavStyle()`（16/16、18+unit、unit、2·unit、2·unit）只差参数；
  `ShellCore::LayoutNav` / `PaintNav` 与 `NavBar::RebuildRects` 共用它。
  `Shell::HandleMessage` 在 `--core-shell` 下点击改走
  `ShellCore::HitTestNav`，hover 脏标记跟 `ShellCore` 的 hover 变化走。
  此前 core-shell 用紧凑几何答命中、用宽松几何画像素，点到的行和看到的
  行差一行。**实测**：默认 96 DPI 侧栏与前一步构建 `diff=0`；core-shell
  下指针 `(90,426)` 的 hover 底色 `410-440`（行矩形 `410..442`）即「机器配置」
  行（紧凑布局 y>368 无行），点击同点切到机器配置页；`test_shell_hal` 增加 14 条断言
  锁定两套预设与 ShellCore 的一致性。
  **门禁**：x64 全量 `BUILD=0`、ctest 34/34、两个 Skia 语法目标退出 0、
  `check-public-headers` 自包含 PASSED、x86 `airecord` +
  `airui_textbox_lab` 退出 0、`check-core-clean` PASSED（57/0）、
  `check-public-headers-clean` PASSED（45 受检 / 0 豁免 / 228 文件 /
  0 平台引用）。**边界**：统一容量分页取代滚动条后 96 DPI 首页由 10 条
  变 7 条（17 页 → 25 页）是有意的；紧凑预设保持固定像素，宽松预设的间距
  随 `Metrics::unit` 缩放。
- 平台层剥离（§ 5）**公开头阶段已全部完成**：批次 1~6 落地——`types.h` 的
  static_assert + 平台中立别名（含 `vkey::*` / `mb::*` / `dt::*`）、4 个头
  清零签名（Responsive/ThemeJson/DrawCall/Accessibility/Fonts）、15 个 Win32
  实现头移到 internal/（批次 2 的 5 个 + 批次 5 的 10 个）、**批次 6 把
  `Canvas` / `Controls` / `Page` / `Shell` / `Widgets` 重写为平台无关公开版
  并提升回 `win32/airui`**，门禁升级为 include 闭包检查，消费层全部改中立类型。
  `AirUi.h` 现在的 include 闭包**零平台 token**，不再传递引入 internal 头。
  `Geometry.h` 从未创建；`Canvas.cpp` 已在批次 11 收口到 `IPainter`（帧 →
  `PaintFrame`，无帧 → `GfxPainter`）。批次 12 再把 `Shell` / `Controls` /
  `Widgets` / `OverlayWindow` 收口，生产绘制路径只剩 `GfxPainter` 适配器
  仍调 `gfx::*`。
  本轮平台无关化改动**已提交**（`git log --oneline -3` 查最近提交）；
  工作区当前只剩未跟踪的 `query`（按 § 4.2 不得提交）。
