#include "Format.h"
#include <windows.h>
#include <cstdio>
#include <vector>

namespace fmt {

std::wstring FormatV(const wchar_t* format, va_list args)
{
    // 先问一次长度，再按精确大小分配，避免调用点各自猜测缓冲区。
    va_list probe;
    va_copy(probe, args);
    const int len = _vscwprintf(format, probe);
    va_end(probe);
    if (len < 0) return std::wstring();

    std::vector<wchar_t> buf(static_cast<size_t>(len) + 1);
    va_list write;
    va_copy(write, args);
    _vsnwprintf_s(buf.data(), buf.size(), _TRUNCATE, format, write);
    va_end(write);
    return std::wstring(buf.data(), static_cast<size_t>(len));
}

std::wstring Format(const wchar_t* format, ...)
{
    va_list args;
    va_start(args, format);
    std::wstring out = FormatV(format, args);
    va_end(args);
    return out;
}

std::wstring RelTime(const std::wstring& created)
{
    SYSTEMTIME st = {}, now = {};
    if (swscanf_s(created.c_str(), L"%hd-%hd-%hd %hd:%hd:%hd",
                  &st.wYear, &st.wMonth, &st.wDay,
                  &st.wHour, &st.wMinute, &st.wSecond) < 3)
        return created;

    GetLocalTime(&now);

    FILETIME fa = {}, fb = {};
    if (!SystemTimeToFileTime(&st, &fa) || !SystemTimeToFileTime(&now, &fb))
        return created;

    ULARGE_INTEGER ua = { fa.dwLowDateTime, fa.dwHighDateTime };
    ULARGE_INTEGER ub = { fb.dwLowDateTime, fb.dwHighDateTime };
    long long diffSec = (long long)((ub.QuadPart - ua.QuadPart) / 10000000ULL);
    if (diffSec < 0) diffSec = 0;

    if (diffSec < 60)      return L"刚刚";
    if (diffSec < 3600)    return Format(L"%d 分钟前", (int)(diffSec / 60));
    if (diffSec < 86400)   return Format(L"%d 小时前", (int)(diffSec / 3600));
    if (diffSec < 7 * 86400) return Format(L"%d 天前", (int)(diffSec / 86400));
    if (st.wYear == now.wYear) {
        return Format(L"%d月%d日 %02d:%02d",
                      st.wMonth, st.wDay, st.wHour, st.wMinute);
    }
    return Format(L"%d年%d月%d日", st.wYear, st.wMonth, st.wDay);
}

std::wstring SizeMB(long long mb)
{
    if (mb >= 1024) return Format(L"%.1f GB", mb / 1024.0);
    return Format(L"%d MB", (int)mb);
}

std::wstring SizeBytes(long long bytes)
{
    if (bytes <= 0) return L"—";
    return SizeMB(bytes / (1024 * 1024));
}

} // namespace fmt
