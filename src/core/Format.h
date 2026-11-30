#pragma once
// ============================================================
// Format.h — 展示层格式化工具
// ============================================================
#include <cstdarg>
#include <string>

namespace fmt {

// 变参宽字符格式化：返回 std::wstring，调用点不再自己算固定缓冲。
// 只允许业务层（app-common）使用；平台后端仍走各自的 Win32 日志路径。
std::wstring FormatV(const wchar_t* format, va_list args);
std::wstring Format(const wchar_t* format, ...);

// 相对时间：刚刚 / N 分钟前 / N 小时前 / N 天前 / M月D日 HH:MM / Y年M月D日
std::wstring RelTime(const std::wstring& createdAt);

// 容量：MB → "512 MB" / "1.5 GB"
std::wstring SizeMB(long long mb);

// 容量：字节 → 同上（<=0 返回 "—"）
std::wstring SizeBytes(long long bytes);

} // namespace fmt
