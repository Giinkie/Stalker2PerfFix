#include "common.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace s2pf {
namespace {

SRWLOCK g_logLock = SRWLOCK_INIT;
HANDLE g_logFile = INVALID_HANDLE_VALUE;
std::wstring g_logDir;

#ifdef S2PF_SELFTEST
std::vector<std::string> g_selfTestLines;
#endif

void WriteRawLine(const char* line, size_t len)
{
    if (g_logFile != INVALID_HANDLE_VALUE && len > 0) {
        DWORD written = 0;
        WriteFile(g_logFile, line, static_cast<DWORD>(len), &written, nullptr);
    }
}

void LogV(const char* fmt, va_list ap)
{
    SYSTEMTIME st{};
    GetLocalTime(&st);

    char msg[2048];
    const int msgLen = std::vsnprintf(msg, sizeof(msg), fmt, ap);
    if (msgLen < 0) return;

    char line[2112];
    const int lineLen = std::snprintf(
        line, sizeof(line), "[%02u:%02u:%02u.%03u] %s\r\n",
        st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, msg);
    if (lineLen <= 0) return;

    const size_t total = static_cast<size_t>(lineLen) < sizeof(line) ? static_cast<size_t>(lineLen) : sizeof(line) - 1;

    AcquireSRWLockExclusive(&g_logLock);
    WriteRawLine(line, total);
#ifdef S2PF_SELFTEST
    g_selfTestLines.emplace_back(msg);
#endif
    ReleaseSRWLockExclusive(&g_logLock);
}

}  // namespace

void OpenLog(const std::wstring& path)
{
    const size_t slash = path.find_last_of(L"\\/");
    g_logDir = slash == std::wstring::npos ? L"." : path.substr(0, slash);

    AcquireSRWLockExclusive(&g_logLock);
    if (g_logFile != INVALID_HANDLE_VALUE) {
        CloseHandle(g_logFile);
        g_logFile = INVALID_HANDLE_VALUE;
    }
    g_logFile = CreateFileW(
        path.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    ReleaseSRWLockExclusive(&g_logLock);
}

void SetLogDirectory(const std::wstring& dir)
{
    g_logDir = dir;
}

const std::wstring& LogDirectory()
{
    return g_logDir;
}

void CloseLog()
{
    AcquireSRWLockExclusive(&g_logLock);
    if (g_logFile != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(g_logFile);
        CloseHandle(g_logFile);
        g_logFile = INVALID_HANDLE_VALUE;
    }
    ReleaseSRWLockExclusive(&g_logLock);
}

void Log(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    LogV(fmt, ap);
    va_end(ap);
}

void LogDebug(const char* fmt, ...)
{
    if (ActiveConfig().logLevel < 2) return;
    va_list ap;
    va_start(ap, fmt);
    LogV(fmt, ap);
    va_end(ap);
}

#ifdef S2PF_SELFTEST
const std::vector<std::string>& GetSelfTestLog()
{
    return g_selfTestLines;
}

void ClearSelfTestLog()
{
    AcquireSRWLockExclusive(&g_logLock);
    g_selfTestLines.clear();
    ReleaseSRWLockExclusive(&g_logLock);
}
#endif

}  // namespace s2pf
