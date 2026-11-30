#!/usr/bin/env bash
# ============================================================
# AirUI - tool plugin ABI gate (no SDK, no platform headers)
#
# 工具插件 ABI 是跨编译器契约：插件 DLL 只允许 include
# src/pluginapi/airui_tool_abi.h，宿主侧的清单解析与注册表必须平台无关。
# 这个门禁在 Linux/macOS/Windows(Git Bash) 上都能跑：
#   1) ABI 头只 include <stddef.h> / <stdint.h>
#   2) 头本身在 C99 和 C++17 下都能编译（纯 C 插件可用）
#   3) 一个最小插件 TU（5 个导出符号）能编译
#   4) 平台无关的 toolbox 实现与样例能编译
# ============================================================
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/.." && pwd)"
cxx="${CXX:-g++}"
cc="${CC:-cc}"

# clang 的 -W 集合与 gcc 不同（macOS 上 g++ 就是 clang），只在非 clang 上
# 把警告当错误，避免门禁因编译器差异假红。
cxx_warn="-Wall -Wextra"
case "$cxx" in
  *clang*) ;;
  *) cxx_warn="$cxx_warn -Werror" ;;
esac
c_warn="-Wall -Wextra"
case "$cc" in
  *clang*) ;;
  *) c_warn="$c_warn -Werror" ;;
esac

header="$root/src/pluginapi/airui_tool_abi.h"

# ---- 1. 头文件只能依赖 C 标准库的两个最小头 ----
bad="$(grep -nE '^[[:space:]]*#[[:space:]]*include[[:space:]]*<' "$header" \
       | grep -vE '<(stddef|stdint)\.h>' || true)"
if [ -n "$bad" ]; then
    echo "FAILED: airui_tool_abi.h includes something other than <stddef.h>/<stdint.h>:"
    echo "$bad"
    exit 1
fi

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

# ---- 2. 最小插件 TU：5 个导出符号的形状必须能编译 ----
cat > "$tmp/plugin.cpp" <<'EOF'
#include "pluginapi/airui_tool_abi.h"

static const char* kManifest =
    "{\"schema\":1,\"id\":\"tool.probe\",\"name\":\"Probe\",\"version\":\"1.0.0\","
    "\"abi\":1,\"contexts\":[\"ui\"]}";

extern "C" {

uint32_t AIRUI_TOOL_CALL airui_tool_abi(void) { return AIRUI_TOOL_ABI; }
const char* AIRUI_TOOL_CALL airui_tool_manifest(void) { return kManifest; }

void* AIRUI_TOOL_CALL airui_tool_create(const AiruiHostApi* host, AiruiContext context)
{
    if (!host || context != AIRUI_CTX_UI) return 0;
    return host->alloc ? host->alloc(host->ctx, 8) : 0;
}

void AIRUI_TOOL_CALL airui_tool_destroy(void* instance, AiruiContext context)
{
    (void)instance;
    (void)context;
}

int AIRUI_TOOL_CALL airui_tool_on_event(void* instance, AiruiContext context,
                                        const AiruiToolEvent* event)
{
    (void)instance;
    (void)context;
    return event ? AIRUI_TOOL_RESULT_OK : AIRUI_TOOL_RESULT_ERROR;
}

} // extern "C"
EOF

# ---- 3. 宿主侧 TU：装载器头在无平台头时也必须自包含 ----
cat > "$tmp/host.cpp" <<'EOF'
#include "toolbox/ToolLoader.h"

int main()
{
    arecord::toolbox::ToolRegistry registry;
    arecord::toolbox::ToolLoader loader(registry);
    registry.SetLog([](const std::string&) {});
    return loader.LoadedCount() == 0 ? 0 : 1;
}
EOF

# ---- 4. 纯 C 插件：ABI 头不是 C++ 专属 ----
cat > "$tmp/plugin_c.c" <<'EOF'
#include "pluginapi/airui_tool_abi.h"

static int probe(void *instance, AiruiContext context, const AiruiToolEvent *event)
{
    (void)instance;
    (void)context;
    return event ? AIRUI_TOOL_RESULT_OK : AIRUI_TOOL_RESULT_ERROR;
}

static void destroy(void *instance, AiruiContext context)
{
    (void)instance;
    (void)context;
}

int main(void)
{
    AiruiHostApi host;
    AiruiToolEvent event;
    int rc;
    host.abi = AIRUI_TOOL_ABI;
    host.size = (uint32_t)sizeof(host);
    host.context = AIRUI_CTX_UI;
    event.size = (uint32_t)sizeof(event);
    event.type = AIRUI_TOOL_EVT_SHOW;
    rc = probe(0, host.context, &event);
    destroy(0, host.context);   /* 也验证 destroy 形状；clang 会报未使用的静态函数 */
    return rc == AIRUI_TOOL_RESULT_OK ? 0 : 1;
}
EOF

echo "CXX $(basename "$cxx")"
"$cxx" -std=c++17 $cxx_warn -fsyntax-only -I "$root/src" "$tmp/plugin.cpp"
"$cxx" -std=c++17 $cxx_warn -fsyntax-only -I "$root/src" "$tmp/host.cpp"
"$cxx" -std=c++17 $cxx_warn -fsyntax-only -I "$root/src" \
    "$root/src/toolbox/ToolManifest.cpp" \
    "$root/src/toolbox/ToolCatalog.cpp" \
    "$root/src/toolbox/ToolRegistry.cpp"
"$cxx" -std=c++17 $cxx_warn -fsyntax-only -I "$root/src" \
    -DAIRUI_TOOL_SAMPLE=1 "$root/samples/tool-hello/tool_hello.cpp"

echo "CC  $(basename "$cc")"
"$cc" -std=c99 $c_warn -fsyntax-only -I "$root/src" "$tmp/plugin_c.c"

echo "check-tool-abi: PASSED (C99 + C++17 host/plugin TUs, 5 exports, platform-free toolbox)"
