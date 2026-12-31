#pragma once

#include <string>
#include <fstream>
#include <filesystem>
#include <vector>
#include <functional>
#include <system_error>
#include <cstdint>

#if defined(_WIN32)

#ifndef NOMINMAX
#define NOMINMAX
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <Windows.h>

#elif defined(__linux__) && !defined(__ANDROID__)

#include <unistd.h>

#endif

#include "core/Logger.h"

namespace fs = std::filesystem;

class EngineConfig {
public:



    // ============================================================
    // UTF-8 PATH CONVERSION
    // ============================================================

    // filesystem::path -> UTF-8 string
    static std::string PathToUtf8(const fs::path& p) {

        if (p.empty())
            return "";

        try {
            auto utf8 = p.u8string();

            return std::string(
                reinterpret_cast<const char*>(utf8.data()),
                utf8.size()
            );
        }
        catch (...) {
            return p.string();
        }
    }


    // UTF-8 string -> filesystem::path
    static fs::path PathFromUtf8(const std::string& text) {

        std::u8string utf8;
        utf8.reserve(text.size());

        for (unsigned char c : text) {
            utf8.push_back(static_cast<char8_t>(c));
        }

        return fs::path(utf8);
    }


    // ============================================================
    // CURRENT DIRECTORY
    // ============================================================

    static fs::path GetCurrentDir() {

        std::error_code ec;

        fs::path path = fs::current_path(ec);

        if (ec)
            return {};

        return path;
    }


    // ============================================================
    // EXECUTABLE DIRECTORY
    // ============================================================

    static fs::path GetExeDir() {

#if defined(_WIN32)

        std::vector<wchar_t> buffer(32768, L'\0');

        DWORD len = GetModuleFileNameW(
            nullptr,
            buffer.data(),
            static_cast<DWORD>(buffer.size())
        );

        if (len == 0 || len >= buffer.size())
            return {};

        fs::path executable(
            std::wstring(buffer.data(), len)
        );

        return executable.parent_path();


#elif defined(__linux__) && !defined(__ANDROID__)

        std::vector<char> buffer(4096);

        while (buffer.size() <= 1024 * 1024) {

            ssize_t len = readlink(
                "/proc/self/exe",
                buffer.data(),
                buffer.size()
            );

            if (len < 0)
                return {};

            if (static_cast<size_t>(len) < buffer.size()) {

                fs::path executable(
                    std::string(buffer.data(), static_cast<size_t>(len))
                );

                return executable.parent_path();
            }

            buffer.resize(buffer.size() * 2);
        }

        return {};


#else

        // Android will receive its own application path provider
        // during the Android platform integration.
        return GetCurrentDir();

#endif
    }


    // ============================================================
    // ENGINE ROOT
    // ============================================================

    static fs::path GetEngineRoot() {

        fs::path exeDir = GetExeDir();

        if (exeDir.empty())
            exeDir = GetCurrentDir();

        if (exeDir.empty())
            return {};


        // If executable is inside Editor/,
        // engine root is one directory above.
        if (exeDir.filename() == fs::path("Editor") &&
            exeDir.has_parent_path()) {

            return exeDir.parent_path();
        }


        // Executable directory is already engine root.
        if (Exists(exeDir / "Resource") ||
            Exists(exeDir / "fros.cfg")) {

            return exeDir;
        }


        // Check parent directory.
        if (exeDir.has_parent_path()) {

            fs::path parent = exeDir.parent_path();

            if (Exists(parent / "Resource"))
                return parent;
        }

        return exeDir;
    }


    // ============================================================
    // ENGINE DIRECTORIES
    // ============================================================

    static fs::path GetResourceDir() {
        return GetEngineRoot() / "Resource";
    }

    static fs::path GetProjectDir() {
        return GetEngineRoot() / "Project";
    }

    static fs::path GetGameSDKDir() {
        return GetEngineRoot() / "GameSDK";
    }


    // ============================================================
    // RESOURCE PATH RESOLUTION
    // ============================================================

    static fs::path ResolveResourcePath(const std::string& name) {

        if (name.empty())
            return {};

        fs::path p = PathFromUtf8(name);

        if (p.is_absolute() && Exists(p))
            return p;


        fs::path root = GetEngineRoot();
        fs::path exeDir = GetExeDir();
        fs::path currentDir = GetCurrentDir();


        std::vector<fs::path> candidates = {

            GetResourceDir() / p,

            root / p,

            root / "CORE" / p,

            exeDir / p,

            exeDir / "shaders" / p,

            currentDir / p
        };


        for (const auto& candidate : candidates) {

            if (Exists(candidate))
                return candidate;
        }

        return {};
    }


    // ============================================================
    // CONFIG PATH RESOLUTION
    // ============================================================

    static fs::path ResolveConfigPath(const std::string& name) {

        if (name.empty())
            return {};

        fs::path p = PathFromUtf8(name);

        if (p.is_absolute() && Exists(p))
            return p;


        fs::path root = GetEngineRoot();
        fs::path exeDir = GetExeDir();
        fs::path currentDir = GetCurrentDir();


        std::vector<fs::path> candidates = {

            root / p,

            exeDir / p,

            root / "Project" / p,

            root / "CORE" / p,

            exeDir / ".." / p,

            currentDir / p
        };


        for (const auto& candidate : candidates) {

            if (Exists(candidate))
                return candidate;
        }

        return {};
    }


    // ============================================================
    // DEFAULT CONFIG
    // ============================================================

    static void EnsureDefaultConfig() {

        fs::path root = GetEngineRoot();

        if (root.empty()) {
            FROS_LOG_ERR("[CONFIG] Cannot determine engine root.");
            return;
        }


        std::error_code ec;

        fs::create_directories(root, ec);

        if (ec) {
            FROS_LOG_ERR(
                "[CONFIG] Cannot create engine directory: %s",
                ec.message().c_str()
            );
            return;
        }


        fs::path cfg = root / "fros.cfg";


        if (Exists(cfg))
            return;


        std::ofstream out(cfg);

        if (!out.is_open()) {
            FROS_LOG_ERR(
                "[CONFIG] Cannot create '%s'",
                PathToUtf8(cfg).c_str()
            );
            return;
        }


        out << "# FroS Engine Configuration\n";
        out << "# Comments: # ; -- //\n";

        out << "sys_LogVerbosity 2\n";

        out << "# rnd_stats 1\n";
        out << "# gam_gizmo_snap 1\n";
        out << "# gam_gizmo_world 0\n";
        out << "# pos 0 1 0\n";

        out.close();


        FROS_LOG_INFO(
            "[CONFIG] Created default fros.cfg at '%s'",
            PathToUtf8(cfg).c_str()
        );
    }


    // ============================================================
    // EXECUTE CONFIG FILE
    // ============================================================

    template <typename Executor>
    static int ExecuteFile(
        const std::string& filename,
        Executor&& executeLine,
        bool quietIfMissing = false
    ) {

        fs::path p = ResolveConfigPath(filename);


        if (p.empty()) {

            if (!quietIfMissing) {
                FROS_LOG_WARN(
                    "[CONFIG] File not found: '%s'",
                    filename.c_str()
                );
            }

            return 0;
        }


        std::ifstream in(p);

        if (!in.is_open()) {

            FROS_LOG_WARN(
                "[CONFIG] Failed to open: %s",
                PathToUtf8(p).c_str()
            );

            return 0;
        }


        FROS_LOG_INFO(
            "[CONFIG] Executing '%s'",
            PathToUtf8(p).c_str()
        );


        std::string line;

        int lineNum = 0;
        int executed = 0;


        while (std::getline(in, line)) {

            ++lineNum;


            // Remove inline comments.
            size_t c1 = line.find("--");

            if (c1 != std::string::npos)
                line.resize(c1);


            size_t c2 = line.find("//");

            if (c2 != std::string::npos)
                line.resize(c2);


            // Trim left side.
            size_t start = line.find_first_not_of(" \t\r\n");

            if (start == std::string::npos)
                continue;


            // Full-line comments.
            if (line[start] == '#' || line[start] == ';')
                continue;


            line = line.substr(start);


            // Trim right side.
            size_t end = line.find_last_not_of(" \t\r\n");

            line = line.substr(0, end + 1);

            if (line.empty())
                continue;


            // key = value -> key value
            size_t eq = line.find('=');

            if (eq != std::string::npos)
                line[eq] = ' ';


            FrosLogger::Get().Push(
                LogLevel::Verbose,
                "[CONFIG] " + filename + ":" +
                std::to_string(lineNum) + " > " + line
            );


            executeLine(line);

            ++executed;
        }


        FROS_LOG_INFO(
            "[CONFIG] '%s': %d command(s).",
            filename.c_str(),
            executed
        );


        return executed;
    }


    // ============================================================
    // STARTUP CONFIGURATION CHAIN
    // ============================================================

    template <typename Executor>
    static void LoadStartupChain(Executor&& executeLine) {

        EnsureDefaultConfig();

        ExecuteFile("fros.cfg", executeLine, false);

        ExecuteFile("system.cfg", executeLine, true);

        ExecuteFile("autoexec.cfg", executeLine, true);

        ExecuteFile("editor.cfg", executeLine, true);
    }


private:

    // ============================================================
    // SAFE FILESYSTEM CHECK
    // ============================================================

    static bool Exists(const fs::path& path) {

        if (path.empty())
            return false;

        std::error_code ec;

        bool result = fs::exists(path, ec);

        return result && !ec;
    }

};