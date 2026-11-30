// ============================================================
// AirUI - CollectorPluginHost.cpp (Windows)
// 后台采集宿主：扫描插件目录，只装载声明 service 上下文的 DLL。
//
// 目录遍历统一用 std::filesystem（已随 C++17 可用），这样平台相关
// 代码只剩「取 exe 目录」和「读环境变量」两处，逻辑部分便于白盒复现。
// 扫描顺序固定为：目标目录 *.dll（按名排序）→ 一层子目录的 *.dll；
// 插件之间不应依赖装载顺序，排序只是为了日志与测试可重复。
// ============================================================
#include "toolbox/CollectorPluginHost.h"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <vector>

namespace arecord {
namespace toolbox {

namespace {

namespace fs = std::filesystem;

// 一个目录里堆几百个 DLL 多半是放错了位置；截断并写一条日志，
// 避免服务启动被无关文件拖慢。
constexpr std::size_t kMaxDlls = 64;

std::wstring ModuleDir()
{
    wchar_t buffer[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return std::wstring();
    std::wstring path(buffer, length);
    const std::wstring::size_type slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return std::wstring();
    return path.substr(0, slash);
}

std::string Utf8FromWide(const std::wstring& wide)
{
    if (wide.empty()) return std::string();
    const int need = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(),
                                         static_cast<int>(wide.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (need <= 0) return std::string();
    std::string out(static_cast<size_t>(need), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()),
                        &out[0], need, nullptr, nullptr);
    return out;
}

bool HasDllExtension(const fs::path& path)
{
    std::wstring ext = path.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return ext == L".dll";
}

void CollectDlls(const fs::path& dir, std::vector<fs::path>& out)
{
    std::error_code ec;
    fs::directory_iterator it(dir, ec);
    const fs::directory_iterator end;
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code fileError;
        if (!it->is_regular_file(fileError) || fileError) continue;
        if (HasDllExtension(it->path())) out.push_back(it->path());
    }
}

} // namespace

CollectorPluginHost::CollectorPluginHost() = default;
CollectorPluginHost::~CollectorPluginHost() { Stop(); }

void CollectorPluginHost::SetLog(LogFn log)
{
    m_log = std::move(log);
}

void CollectorPluginHost::SetExeDir(const std::wstring& exeDir)
{
    m_exeDir = exeDir;
}

void CollectorPluginHost::SetDirectory(const std::wstring& path)
{
    m_override = path;
}

bool CollectorPluginHost::HasExplicitTarget() const
{
    if (!m_override.empty()) return true;
    wchar_t buffer[2] = {};
    return GetEnvironmentVariableW(L"AIRUI_TOOL_DLL", buffer, 2) > 0;
}

std::wstring CollectorPluginHost::Target() const
{
    std::wstring raw = m_override;
    if (raw.empty()) {
        wchar_t buffer[32768] = {};
        const DWORD length = GetEnvironmentVariableW(L"AIRUI_TOOL_DLL", buffer, 32768);
        if (length > 0 && length < 32768) raw.assign(buffer, length);
    }
    if (raw.empty()) raw = L"plugins";

    fs::path path(raw);
    if (path.is_relative()) {
        const std::wstring base = m_exeDir.empty() ? ModuleDir() : m_exeDir;
        path = fs::path(base) / path;
    }
    return path.lexically_normal().wstring();
}

void CollectorPluginHost::LoadFile(const std::wstring& file, std::size_t& loaded)
{
    std::string error;
    if (m_loader->Load(file, AIRUI_CTX_SERVICE, error)) {
        ++loaded;
        return;
    }
    const std::wstring name = fs::path(file).filename().wstring();
    LogLine("[tool] reject " + Utf8FromWide(name) + ": " + error);
}

void CollectorPluginHost::Scan(const std::wstring& target, std::size_t& loaded)
{
    std::error_code ec;
    if (fs::is_regular_file(target, ec) && !ec) {
        LoadFile(target, loaded);
        return;
    }
    if (!fs::is_directory(target, ec) || ec) return;

    std::vector<fs::path> files;
    CollectDlls(fs::path(target), files);

    std::vector<fs::path> subdirs;
    {
        fs::directory_iterator it(fs::path(target), ec);
        const fs::directory_iterator end;
        for (; !ec && it != end; it.increment(ec)) {
            std::error_code dirError;
            if (it->is_directory(dirError) && !dirError) subdirs.push_back(it->path());
        }
    }
    std::sort(subdirs.begin(), subdirs.end());
    for (const fs::path& dir : subdirs) {
        if (files.size() >= kMaxDlls) break;
        CollectDlls(dir, files);
    }

    if (files.size() > kMaxDlls) {
        LogLine("[tool] too many plugin DLLs, only the first "
                + std::to_string(kMaxDlls) + " are scanned");
        files.resize(kMaxDlls);
    }
    std::sort(files.begin(), files.end());

    for (const fs::path& file : files) LoadFile(file.wstring(), loaded);
}

std::size_t CollectorPluginHost::Start()
{
    if (m_running) return 0;
    if (!m_loader) m_loader = std::make_unique<ToolLoader>(m_registry);

    m_registry.Clear();
    m_registry.SetLog([this](const std::string& line) { LogLine(line); });

    AiruiHostApi host{};
    host.ctx   = this;
    host.log   = &CollectorPluginHost::HostLog;
    host.alloc = &CollectorPluginHost::HostAlloc;
    host.free  = &CollectorPluginHost::HostFree;
    m_loader->SetHost(host);

    // 服务侧真实能力：写日志、借宿主内存。DB / IPC 等还没接线，
    // 声明不了就不声明，缺能力的插件宁可判不可用（见 SDK §3.4）。
    m_loader->SetCaps(0, AIRUI_TOOL_CAP_LOG | AIRUI_TOOL_CAP_ALLOC);
    m_running = true;

    const std::wstring target = Target();
    std::error_code ec;
    const bool exists = fs::exists(target, ec) && !ec;
    if (!exists) {
        // 默认目录缺失是「没装插件」，必须零日志零副作用；只有显式
        // 指定路径（SetDirectory / AIRUI_TOOL_DLL）写错才值得提示。
        if (HasExplicitTarget()) {
            LogLine("[tool] plugin path not found: " + Utf8FromWide(target));
        }
        return 0;
    }

    std::size_t loaded = 0;
    Scan(target, loaded);
    if (loaded > 0) {
        LogLine("[tool] service plugins loaded=" + std::to_string(loaded));
    }
    return loaded;
}

void CollectorPluginHost::Stop()
{
    if (m_loader) {
        m_loader->DestroyAll();
        m_loader.reset();
    }
    m_running = false;
}

std::size_t CollectorPluginHost::LoadedCount() const
{
    return m_loader ? m_loader->LoadedCount() : 0;
}

bool CollectorPluginHost::IsInstantiated(const std::string& id, AiruiContext context) const
{
    return m_loader && m_loader->IsInstantiated(id, context);
}

void AIRUI_TOOL_CALL CollectorPluginHost::HostLog(void* ctx, int level, const char* utf8)
{
    (void)level;
    if (auto* self = static_cast<CollectorPluginHost*>(ctx)) {
        if (utf8) self->LogLine(utf8);
    }
}

void* AIRUI_TOOL_CALL CollectorPluginHost::HostAlloc(void* ctx, size_t bytes)
{
    (void)ctx;
    return std::malloc(bytes ? bytes : 1);
}

void AIRUI_TOOL_CALL CollectorPluginHost::HostFree(void* ctx, void* block)
{
    (void)ctx;
    std::free(block);
}

} // namespace toolbox
} // namespace arecord
