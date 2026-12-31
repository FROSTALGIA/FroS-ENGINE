#pragma once

#include <string>
#include <vector>
#include <chrono>
#include <ctime>
#include <cstdio>
#include <cstdarg>
#include <algorithm>
#include <fstream>
#include <filesystem>
#include <thread>
#include <cstring>
#include <cstdint>
#include <iterator>
#include <system_error>
#include <unordered_map>
#include <mutex>

#if defined(_WIN32)

#ifndef NOMINMAX
#define NOMINMAX
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <Windows.h>

#if defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_X64))
#include <intrin.h>
#endif

#elif defined(__linux__) || defined(__ANDROID__)

#include <unistd.h>
#include <sys/utsname.h>

#endif


enum class LogVerbosity {
    Minimal = 1,
    Normal = 2,
    Verbose = 3
};

enum class LogLevel {
    Critical,
    Info,
    Verbose,
    Warn,
    Error,
    Command
};

struct LogEntry {
    LogLevel level;
    std::string time;
    std::string message;
};


class FrosLogger {
public:

    static FrosLogger& Get() {
        static FrosLogger inst;
        return inst;
    }

    // ------------------------------------------------------------
    // Settings
    // ------------------------------------------------------------

    void SetVerbosity(int v) {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Verbosity = std::clamp(v, 1, 3);
    }

    int GetVerbosity() const {
        std::lock_guard<std::mutex> lock(m_Mutex);
        return m_Verbosity;
    }

    const char* GetVerbosityName() const {
        std::lock_guard<std::mutex> lock(m_Mutex);

        switch (m_Verbosity) {
        case 1: return "Minimal (1)";
        case 2: return "Normal (2)";
        case 3: return "Verbose (3)";
        default: return "Unknown";
        }
    }

    // Позволяет платформенному слою задать каталог логов.
    // Особенно пригодится для Android.
    void SetLogDirectory(const std::filesystem::path& directory) {
        if (m_File.is_open())
            m_File.close();

        m_LogDirectory = directory;
        m_TriedOpenFile = false;
    }


    // ------------------------------------------------------------
    // Session
    // ------------------------------------------------------------

    void BeginSession() {

        if (m_File.is_open())
            m_File.close();

        m_File.clear();
        m_TriedOpenFile = false;

        m_Entries.clear();
        m_Dirty = true;

        EnsureLogFile();

        if (!m_File.is_open())
            return;

        WriteSessionLine("============================================================");
        WriteSessionLine("FroSEngine Startup Log");
        WriteSessionLine("============================================================");

        WriteSessionLine("Log Started at: " + CurrentDateTime());
        WriteSessionLine("Engine: FroSEngine");
        WriteSessionLine(std::string("Build: ") + __DATE__ + " " + __TIME__);

        WriteSessionLine(
            sizeof(void*) == 8
            ? "Running 64 bit version"
            : "Running 32 bit version"
        );

        WriteSessionLine("Executable: " + GetExecutablePathUtf8());
        WriteSessionLine("Command Line: " + GetCommandLineUtf8());

        WriteSessionLine("------------------------------------------------------------");
        WriteSessionLine("System Information");
        WriteSessionLine("------------------------------------------------------------");

        WriteSessionLine("Operating System: " + GetOperatingSystemName());
        WriteSessionLine("CPU: " + GetCpuName());

        const unsigned int cpuCount = std::thread::hardware_concurrency();

        WriteSessionLine(
            "Logical processors: " +
            std::to_string(cpuCount)
        );

        WriteMemoryInformation();

        WriteSessionLine("============================================================");
        WriteSessionLine("Engine Initialization");
        WriteSessionLine("============================================================");
    }


    // ------------------------------------------------------------
    // Log entries
    // ------------------------------------------------------------

    void WriteSessionLine(const std::string& message) {

        LogEntry e;
        e.level = LogLevel::Info;
        e.time = CurrentTime();
        e.message = message;

        m_Entries.push_back(e);
        m_Dirty = true;

        WriteEntryToFile(e);
    }

    void WriteEntryToFile(const LogEntry& e) {

        if (!m_File.is_open())
            return;

        const char* tag = "INFO";

        switch (e.level) {
        case LogLevel::Critical: tag = "CRIT"; break;
        case LogLevel::Info:     tag = "INFO"; break;
        case LogLevel::Verbose:  tag = "VERB"; break;
        case LogLevel::Warn:     tag = "WARN"; break;
        case LogLevel::Error:    tag = "ERR "; break;
        case LogLevel::Command:  tag = "CMD "; break;
        }

        m_File
            << e.time
            << " [TID:" << GetCurrentThreadId() << "]"
            << " [" << tag << "] "
            << e.message
            << "\n";

        m_File.flush();
    }

    void Push(LogLevel level, const std::string& msg) {
        std::lock_guard<std::mutex> lock(m_Mutex);

        LogEntry e;
        e.level = level;
        e.time = CurrentTime();
        e.message = msg;

        // ----------------------------------------------------
        // 1. Записываем ВСЕ сообщения в файл.
        // ----------------------------------------------------

        EnsureLogFile();

        if (m_File.is_open()) {
            WriteEntryToFile(e);
        }

        // ----------------------------------------------------
        // 2. Проверяем настройки отображения консоли.
        // ----------------------------------------------------

        bool showInConsole = true;

        if (level == LogLevel::Verbose && m_Verbosity < 3)
            showInConsole = false;

        if (level == LogLevel::Info && m_Verbosity < 2)
            showInConsole = false;

        // ----------------------------------------------------
        // 3. Ограничиваем повторяющиеся ошибки.
        // ----------------------------------------------------

        const bool isError =
            level == LogLevel::Warn ||
            level == LogLevel::Error ||
            level == LogLevel::Critical;

        if (isError) {
            std::string key;

            key.reserve(msg.size() + 2);

            key.push_back(static_cast<char>(level));
            key.push_back('\0');
            key += msg;

            unsigned int& count = m_ConsoleRepeatCounts[key];

            // Счётчик ограничиваем четырьмя:
            // три отображения + признак подавления.
            if (count < 4)
                ++count;

            if (count > MAX_CONSOLE_REPEATS)
                showInConsole = false;
        }

        // ----------------------------------------------------
        // 4. Добавляем сообщение в интерфейс.
        // ----------------------------------------------------

        if (showInConsole) {
            m_Entries.push_back(e);
            m_Dirty = true;
        }
    }


    // ------------------------------------------------------------
    // Public logging functions
    // ------------------------------------------------------------

    static void Critical(const char* fmt, ...) {
        char b[4096];

        va_list a;
        va_start(a, fmt);
        std::vsnprintf(b, sizeof(b), fmt, a);
        va_end(a);

        Get().Push(LogLevel::Critical, b);
    }

    static void Info(const char* fmt, ...) {
        char b[4096];

        va_list a;
        va_start(a, fmt);
        std::vsnprintf(b, sizeof(b), fmt, a);
        va_end(a);

        Get().Push(LogLevel::Info, b);
    }

    static void Verbose(const char* fmt, ...) {
        char b[4096];

        va_list a;
        va_start(a, fmt);
        std::vsnprintf(b, sizeof(b), fmt, a);
        va_end(a);

        Get().Push(LogLevel::Verbose, b);
    }

    static void Warn(const char* fmt, ...) {
        char b[4096];

        va_list a;
        va_start(a, fmt);
        std::vsnprintf(b, sizeof(b), fmt, a);
        va_end(a);

        Get().Push(LogLevel::Warn, b);
    }

    static void Error(const char* fmt, ...) {
        char b[4096];

        va_list a;
        va_start(a, fmt);
        std::vsnprintf(b, sizeof(b), fmt, a);
        va_end(a);

        Get().Push(LogLevel::Error, b);
    }

    static void Command(const char* fmt, ...) {
        char b[4096];

        va_list a;
        va_start(a, fmt);
        std::vsnprintf(b, sizeof(b), fmt, a);
        va_end(a);

        Get().Push(LogLevel::Command, b);
    }


    // ------------------------------------------------------------
    // Console access
    // ------------------------------------------------------------

    void Clear() {
        std::lock_guard<std::mutex> lock(m_Mutex);

        m_Entries.clear();
        m_Dirty = true;
        m_ConsoleRepeatCounts.clear();

        // Счётчики повторов НЕ сбрасываем.
        // Очистка интерфейса не должна снова разрешать спам.
    }

    std::vector<LogEntry> GetEntriesSnapshot() const {
        std::lock_guard<std::mutex> lock(m_Mutex);
        return m_Entries;
    }

    bool ConsumeDirty() {
        std::lock_guard<std::mutex> lock(m_Mutex);

        bool dirty = m_Dirty;
        m_Dirty = false;

        return dirty;
    }


    // ------------------------------------------------------------
    // System information
    // ------------------------------------------------------------

    static std::string WideToUtf8(const wchar_t* text) {

        if (!text)
            return {};

        std::string result;

#if defined(_WIN32)

        int len = static_cast<int>(std::wcslen(text));

        if (len == 0)
            return {};

        int size = WideCharToMultiByte(
            CP_UTF8, 0, text, len,
            nullptr, 0, nullptr, nullptr
        );

        if (size <= 0)
            return {};

        result.resize(size);

        WideCharToMultiByte(
            CP_UTF8, 0, text, len,
            result.data(), size, nullptr, nullptr
        );

#else

        // Переносимое преобразование wchar_t в UTF-8.
        for (size_t i = 0; text[i] != L'\0'; ++i) {

            uint32_t cp = static_cast<uint32_t>(text[i]);

            // Обработка UTF-16 surrogate pair.
            if constexpr (sizeof(wchar_t) == 2) {
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    uint32_t low = static_cast<uint32_t>(text[i + 1]);

                    if (low >= 0xDC00 && low <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                        ++i;
                    }
                }
            }

            if (cp <= 0x7F) {
                result.push_back(static_cast<char>(cp));
            }
            else if (cp <= 0x7FF) {
                result.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                result.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
            else if (cp <= 0xFFFF) {
                result.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                result.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                result.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
            else if (cp <= 0x10FFFF) {
                result.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                result.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                result.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                result.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
        }

#endif

        return result;
    }


    static std::string GetExecutablePathUtf8() {

        std::filesystem::path path = GetExecutablePathNative();

        if (path.empty())
            return "Unknown";

        const auto u8 = path.u8string();

        return std::string(
            reinterpret_cast<const char*>(u8.data()),
            u8.size()
        );
    }


    static std::string GetOperatingSystemName() {

#if defined(_WIN32)

        return GetWindowsVersion();

#elif defined(__ANDROID__)

        struct utsname info {};

        if (uname(&info) == 0)
            return std::string("Android (Linux kernel ") + info.release + ")";

        return "Android";

#elif defined(__linux__)

        struct utsname info {};

        if (uname(&info) == 0)
            return std::string("Linux ") + info.release + " (" + info.machine + ")";

        return "Linux";

#else

        return "Unknown OS";

#endif
    }


    // Сохраняем старое имя функции для совместимости.
    static std::string GetWindowsVersion() {

#if defined(_WIN32)

        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);

        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");

        if (!ntdll)
            return "Windows (unknown version)";

        auto fn = reinterpret_cast<RtlGetVersionFn>(
            GetProcAddress(ntdll, "RtlGetVersion")
            );

        if (!fn)
            return "Windows (unknown version)";

        OSVERSIONINFOW ver{};
        ver.dwOSVersionInfoSize = sizeof(ver);

        if (fn(&ver) != 0)
            return "Windows (unknown version)";

        std::string name =
            (ver.dwMajorVersion == 10 && ver.dwBuildNumber >= 22000)
            ? "Windows 11"
            : "Windows";

        return name + " " +
            std::to_string(ver.dwMajorVersion) + "." +
            std::to_string(ver.dwMinorVersion) +
            " (Build " + std::to_string(ver.dwBuildNumber) + ")";

#else

        return "Not Windows";

#endif
    }


    static std::string GetCpuName() {

#if defined(_WIN32) && defined(_MSC_VER) && \
    (defined(_M_IX86) || defined(_M_X64))

        int info[4]{};

        __cpuid(info, 0x80000000);

        unsigned int maxLeaf = static_cast<unsigned int>(info[0]);

        if (maxLeaf >= 0x80000004) {

            char brand[49]{};

            for (unsigned int i = 0; i < 3; ++i) {
                __cpuid(info, 0x80000002 + i);
                std::memcpy(brand + i * 16, info, 16);
            }

            return std::string(brand);
        }

#elif defined(__linux__) || defined(__ANDROID__)

        std::ifstream cpuInfo("/proc/cpuinfo");

        std::string line;

        while (std::getline(cpuInfo, line)) {

            size_t colon = line.find(':');

            if (colon == std::string::npos)
                continue;

            std::string key = line.substr(0, colon);
            std::string value = line.substr(colon + 1);

            if (key == "model name" ||
                key == "Hardware" ||
                key == "Processor") {

                size_t start = value.find_first_not_of(" \t");

                if (start != std::string::npos)
                    return value.substr(start);
            }
        }

#endif

#if defined(_M_X64) || defined(__x86_64__)
        return "x86_64 CPU";
#elif defined(_M_IX86) || defined(__i386__)
        return "x86 CPU";
#elif defined(_M_ARM64) || defined(__aarch64__)
        return "ARM64 CPU";
#elif defined(_M_ARM) || defined(__arm__)
        return "ARM CPU";
#else
        return "Unknown CPU";
#endif
    }


    static std::string GetCommandLineUtf8() {

#if defined(_WIN32)

        return WideToUtf8(GetCommandLineW());

#elif defined(__linux__) || defined(__ANDROID__)

        std::ifstream file("/proc/self/cmdline", std::ios::binary);

        if (!file.is_open())
            return {};

        std::string result(
            std::istreambuf_iterator<char>(file),
            std::istreambuf_iterator<char>()
        );

        for (char& c : result) {
            if (c == '\0')
                c = ' ';
        }

        while (!result.empty() && result.back() == ' ')
            result.pop_back();

        return result;

#else

        return {};

#endif
    }


    static std::string CurrentDateTime() {

        auto now = std::chrono::system_clock::now();
        std::time_t t = std::chrono::system_clock::to_time_t(now);

        std::tm tm{};

#if defined(_WIN32)
        if (localtime_s(&tm, &t) != 0)
            return "Unknown time";
#else
        if (localtime_r(&t, &tm) == nullptr)
            return "Unknown time";
#endif

        char buf[64];

        std::snprintf(
            buf, sizeof(buf),
            "%02d/%02d/%04d %02d:%02d:%02d",
            tm.tm_mon + 1, tm.tm_mday, tm.tm_year + 1900,
            tm.tm_hour, tm.tm_min, tm.tm_sec
        );

        return buf;
    }


private:

    mutable std::mutex m_Mutex;

    std::vector<LogEntry> m_Entries;

    // Количество повторов каждого сообщения в текущей сессии.
    std::unordered_map<std::string, unsigned int> m_ConsoleRepeatCounts;

    bool m_Dirty = false;
    int m_Verbosity = 2;

    std::ofstream m_File;
    bool m_TriedOpenFile = false;

    static constexpr unsigned int MAX_CONSOLE_REPEATS = 3;

    std::filesystem::path m_LogDirectory;


    // ------------------------------------------------------------
    // Executable path
    // ------------------------------------------------------------

    static std::filesystem::path GetExecutablePathNative() {

#if defined(_WIN32)

        wchar_t path[32768]{};

        DWORD len = GetModuleFileNameW(
            nullptr,
            path,
            static_cast<DWORD>(std::size(path))
        );

        if (len == 0 || len >= std::size(path))
            return {};

        return std::filesystem::path(path);

#elif defined(__linux__) || defined(__ANDROID__)

        char path[4096]{};

        ssize_t len = readlink(
            "/proc/self/exe",
            path,
            sizeof(path) - 1
        );

        if (len <= 0)
            return {};

        path[len] = '\0';

        return std::filesystem::path(path);

#else

        return {};

#endif
    }


    // ------------------------------------------------------------
    // Memory information
    // ------------------------------------------------------------

    void WriteMemoryInformation() {

#if defined(_WIN32)

        MEMORYSTATUSEX mem{};
        mem.dwLength = sizeof(mem);

        if (GlobalMemoryStatusEx(&mem)) {

            WriteSessionLine(
                "Physical memory installed: " +
                std::to_string(mem.ullTotalPhys / (1024 * 1024)) + " MB"
            );

            WriteSessionLine(
                "Available memory: " +
                std::to_string(mem.ullAvailPhys / (1024 * 1024)) + " MB"
            );
        }

#elif defined(__linux__) || defined(__ANDROID__)

        std::ifstream memInfo("/proc/meminfo");

        if (!memInfo.is_open())
            return;

        unsigned long long totalKB = 0;
        unsigned long long availableKB = 0;
        unsigned long long freeKB = 0;

        std::string key;
        unsigned long long value = 0;
        std::string unit;

        while (memInfo >> key >> value >> unit) {

            if (key == "MemTotal:")
                totalKB = value;

            else if (key == "MemAvailable:")
                availableKB = value;

            else if (key == "MemFree:")
                freeKB = value;
        }

        if (totalKB > 0) {

            WriteSessionLine(
                "Physical memory installed: " +
                std::to_string(totalKB / 1024) + " MB"
            );

            if (availableKB == 0)
                availableKB = freeKB;

            WriteSessionLine(
                "Available memory: " +
                std::to_string(availableKB / 1024) + " MB"
            );
        }

#endif
    }


    // ------------------------------------------------------------
    // Log file
    // ------------------------------------------------------------

    void EnsureLogFile() {

        if (m_TriedOpenFile)
            return;

        m_TriedOpenFile = true;

        try {

            std::filesystem::path dir = m_LogDirectory;

            if (dir.empty()) {

                std::filesystem::path exePath = GetExecutablePathNative();

                if (!exePath.empty())
                    dir = exePath.parent_path();
            }

            if (dir.empty()) {

                std::error_code ec;
                dir = std::filesystem::current_path(ec);

                if (ec)
                    return;
            }

            // Если программа запущена из папки Editor,
            // лог остаётся на уровень выше, как раньше.
            if (dir.filename() == std::filesystem::path("Editor") &&
                dir.has_parent_path()) {

                dir = dir.parent_path();
            }

            std::error_code ec;
            std::filesystem::create_directories(dir, ec);

            auto path = dir / "FroSEngine.log";

            m_File.open(path, std::ios::out | std::ios::trunc);

            if (m_File.is_open()) {
                m_File << "=== FroS Engine Console Log ===\n";
                m_File.flush();
            }
        }
        catch (...) {
            // Отсутствие файла лога не должно останавливать движок.
        }
    }


    // ------------------------------------------------------------
    // Time
    // ------------------------------------------------------------

    static std::string CurrentTime() {
        auto now = std::chrono::system_clock::now();

        auto time = std::chrono::system_clock::to_time_t(now);

        auto milliseconds =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                now.time_since_epoch()
            ) % 1000;

        std::tm tm{};
        localtime_s(&tm, &time);

        char buf[32];

        snprintf(
            buf,
            sizeof(buf),
            "%02d:%02d:%02d.%03lld",
            tm.tm_hour,
            tm.tm_min,
            tm.tm_sec,
            static_cast<long long>(milliseconds.count())
        );

        return std::string(buf);
    }
};


// ------------------------------------------------------------
// Logging macros
// ------------------------------------------------------------

#define FROS_LOG_CRITICAL(...) FrosLogger::Critical(__VA_ARGS__)
#define FROS_LOG_INFO(...)     FrosLogger::Info(__VA_ARGS__)
#define FROS_LOG_VERBOSE(...)  FrosLogger::Verbose(__VA_ARGS__)
#define FROS_LOG_WARN(...)     FrosLogger::Warn(__VA_ARGS__)
#define FROS_LOG_ERR(...)      FrosLogger::Error(__VA_ARGS__)
#define FROS_LOG_CMD(...)      FrosLogger::Command(__VA_ARGS__)