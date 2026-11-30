#pragma once
// ============================================================
// AirUI - CollectorPluginHost.h (Windows)
//
// 兼容名：服务端宿主原先叫 CollectorPluginHost，现在前台 / 后台共用
// PluginHost，服务端只需要默认上下文（AIRUI_CTX_SERVICE）。新代码直接
// include "toolbox/PluginHost.h" 并显式传上下文。
// ============================================================
#include "toolbox/PluginHost.h"

namespace arecord {
namespace toolbox {

using CollectorPluginHost = PluginHost;

} // namespace toolbox
} // namespace arecord
