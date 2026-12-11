#include "f4se/log_win.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>

#include <cstdio>
#include <mutex>

#include "core/common.h"

namespace ah::f4se {

namespace {
std::mutex g_mutex;
FILE* g_file = nullptr;

const char* LevelName(LogLevel l) {
    switch (l) {
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info: return "INFO ";
        case LogLevel::Warn: return "AVISO";
        default: return "ERRO ";
    }
}
}  // namespace

void LogRaw(const std::string& line) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_file) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    std::fprintf(g_file, "%02u:%02u:%02u.%03u %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, line.c_str());
    std::fflush(g_file);
}

void OpenLog() {
    PWSTR docs = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, &docs)) && docs) {
        std::wstring dir = std::wstring(docs) + L"\\My Games\\Fallout4\\F4SE";
        CoTaskMemFree(docs);
        CreateDirectoryW((dir.substr(0, dir.size() - 5)).c_str(), nullptr);
        CreateDirectoryW(dir.c_str(), nullptr);
        const std::wstring path = dir + L"\\AudioHead.log";
        std::lock_guard<std::mutex> lock(g_mutex);
        g_file = _wfopen(path.c_str(), L"wb");
        if (g_file) std::fwrite("\xEF\xBB\xBF", 1, 3, g_file);  // BOM: Bloco de Notas abre acentos certos
    }
    SetLogSink([](LogLevel level, const std::string& msg) { LogRaw(std::string(LevelName(level)) + " " + msg); });
}

}  // namespace ah::f4se
