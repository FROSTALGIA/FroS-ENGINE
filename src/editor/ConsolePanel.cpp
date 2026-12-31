#include "editor/ConsolePanel.h"
#include "core/CVar.h"
#include "core/Config.h"
#include "core/SoundSystem.h"
#include "core/VFS.h"
#include <sstream>
#include <algorithm>
#include <cmath>
#include <imgui_internal.h>

ConsolePanel::ConsolePanel() {
    RegisterBuiltinCommands();
}

std::vector<std::pair<std::string, ConsolePanel::CommandInfo>>& ConsolePanel::CommandRegistry() {
    static std::vector<std::pair<std::string, CommandInfo>> registry;
    return registry;
}

void ConsolePanel::RegisterCommand(const std::string& name,
    const std::string& description,
    CommandCallback callback) {
    auto& reg = CommandRegistry();
    for (auto& kv : reg) {
        if (kv.first == name) {
            kv.second.description = description;
            kv.second.callback = std::move(callback);
            return;
        }
    }
    reg.push_back({ name, CommandInfo{ description, std::move(callback) } });
}

void ConsolePanel::RegisterBuiltinCommands() {
    static bool initialized = false;
    if (!initialized) {
        initialized = true;

        FROS_CVAR_INT("sys_LogVerbosity",
            "Log verbosity: 1=minimal, 2=normal, 3=verbose",
            2, 1, 3,
            []() {
                auto* cv = CVarRegistry::Get().Find("sys_LogVerbosity");
                if (cv) FrosLogger::Get().SetVerbosity(cv->iValue);
            });

        FROS_CVAR_BOOL("edt_Fullscreen", "Editor fullscreen mode", false, nullptr);
        FROS_CVAR_BOOL("gam_Fullscreen", "Game fullscreen mode", true, nullptr);
        FROS_CVAR_INT("rnd_ShadersAsyncCompiling", "Async shader compilation level 0-3", 3, 0, 3, nullptr);
        FROS_CVAR_BOOL("rnd_ShadersRemoteCompiler", "Enable remote shader compiler", false, nullptr);
        FROS_CVAR_BOOL("rnd_ShadersUserFolder", "Enable user shaders folder", true, nullptr);
        FROS_CVAR_BOOL("sys_FastIterate", "Fast iterate mode (disable effects)", true, nullptr);
        FROS_CVAR_INT("sys_spec", "Graphics preset 0-4", 3, 0, 4, nullptr);
        FROS_CVAR_BOOL("edt_selectionHighlight", "Editor geometry highlighting", false, nullptr);
        FROS_CVAR_STRING("sys_game_folder", "Game content folder path", "Resources", nullptr);
        FROS_CVAR_STRING("sys_dll_game", "Main game DLL name", "CORE", nullptr);
        FROS_CVAR_STRING("snd_SoundMode", "Audio channel mode (stereo/5.1/etc)", "stereo", nullptr);
        FROS_CVAR_INT(
            "res_PackMode",
            "VFS pack read mode: 0=disk, 1=pack+disk, 2=pack only",
            1, 0, 2,
            []() {
                VFS::Get().Reload();
            }
        );
        FROS_CVAR_BOOL("res_PackCompression", "LZ4 compress when packing", true, nullptr);
        FROS_CVAR_BOOL("res_PackEncrypt", "ChaCha20 encrypt when packing", false, nullptr);
        FROS_CVAR_FLOAT("snd_MasterVolume", "Master volume 0..1", 0.8f, 0.0f, 1.0f,
            []() {
                auto* cv = CVarRegistry::Get().Find("snd_MasterVolume");
                if (cv) SoundSystem::SetMasterVolume(cv->fValue);
            });
        FROS_CVAR_BOOL("rnd_BlueShiftHDR", "HDR blueshift effect", false, nullptr);

        RegisterCommand("play", "Play sound: play <file>", [](const Args& args, ConsolePanel&) {
            if (args.empty()) { FROS_LOG_WARN("Usage: play <file>"); return; }
            SoundSystem::PlayOnce(args[0]);
            });
        RegisterCommand("play3d", "Play 3D sound: play3d x y z <file>", [](const Args& args, ConsolePanel&) {
            if (args.size() < 4) { FROS_LOG_WARN("Usage: play3d x y z <file>"); return; }
            try {
                float x = std::stof(args[0]);
                float y = std::stof(args[1]);
                float z = std::stof(args[2]);
                SoundSystem::Play3D(args[3], x, y, z);
            }
            catch (...) {
                FROS_LOG_ERR("play3d: invalid arguments");
            }
            });
        RegisterCommand("soundstop", "Stop all sounds", [](const Args&, ConsolePanel&) {
            SoundSystem::StopAll();
            FROS_LOG_INFO("All sounds stopped.");
            });

        if (auto* cv = CVarRegistry::Get().Find("sys_LogVerbosity"))
            FrosLogger::Get().SetVerbosity(cv->iValue);
    }

    RegisterCommand("help", "List available commands", [](const Args&, ConsolePanel&) {
        const auto& reg = CommandRegistry();
        FROS_LOG_CRITICAL("Commands (%zu):", reg.size());
        for (const auto& kv : reg) {
            FrosLogger::Get().Push(LogLevel::Critical,
                std::string("  ") + kv.first + " - " + kv.second.description);
        }
        FROS_LOG_INFO("CVars: type 'list_cvars' or 'list_cvars <prefix>'.");
        });

    RegisterCommand("list_cvars", "List CVars (optional prefix filter)", [](const Args& args, ConsolePanel&) {
        std::string filter = args.empty() ? "" : args[0];
        int count = 0;
        for (CVar* c : CVarRegistry::Get().GetAll()) {
            if (!filter.empty() && c->Name.find(filter) == std::string::npos) continue;
            char line[256];
            snprintf(line, sizeof(line), "  %-28s = %-16s // %s",
                c->Name.c_str(), c->GetValueString().c_str(), c->Description.c_str());
            FrosLogger::Get().Push(LogLevel::Critical, line);
            ++count;
        }
        FROS_LOG_INFO("Total: %d cvar(s) (filter: '%s')", count, filter.c_str());
        });

    RegisterCommand("clear", "Clear console log", [](const Args&, ConsolePanel&) {
        FrosLogger::Get().Clear();
        });

    RegisterCommand("echo", "Print text back", [](const Args& args, ConsolePanel&) {
        std::string out;
        for (size_t i = 0; i < args.size(); ++i) { if (i) out += " "; out += args[i]; }
        FROS_LOG_INFO("%s", out.c_str());
        });

    RegisterCommand("exec", "Execute config file. Usage: exec <file.cfg>", [](const Args& args, ConsolePanel& console) {
        if (args.empty()) { FROS_LOG_WARN("Usage: exec <file.cfg>"); return; }
        EngineConfig::ExecuteFile(args[0], [&](const std::string& cmdLine) {
            console.Execute(cmdLine);
            });
        });
    RegisterCommand("pack", "Pack Resource/ into .glfut. Usage: pack <out.glfut> [folder]",
        [](const Args& args, ConsolePanel&) {
            if (args.empty()) {
                FROS_LOG_WARN("Usage: pack <output.glfut> [folder]");
                return;
            }
            std::string output = args[0];
            std::string folder = (args.size() > 1) ? args[1] : "";

            bool compress = true;
            bool encrypt = false;
            if (auto* cv = CVarRegistry::Get().Find("res_PackCompression")) compress = cv->bValue;
            if (auto* cv = CVarRegistry::Get().Find("res_PackEncrypt"))     encrypt = cv->bValue;

            if (!VFS::Get().PackFolder(folder, output, compress, encrypt)) {
                FROS_LOG_ERR("pack: failed");
            }
        });
}

void ConsolePanel::Execute(const std::string& commandLine) {
    std::string trimmed = commandLine;

    auto trim = [](std::string& s) {
        size_t first = s.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) {
            s.clear();
            return;
        }

        size_t last = s.find_last_not_of(" \t\r\n");
        s = s.substr(first, last - first + 1);
        };

    trim(trimmed);
    if (trimmed.empty()) return;

    std::istringstream iss(trimmed);

    Args tokens;
    std::string token;

    while (iss >> token)
        tokens.push_back(token);

    if (tokens.empty()) return;

    std::string cmd = tokens[0];
    Args args(tokens.begin() + 1, tokens.end());

    // Поддержка формы: sys_LogVerbosity=3
    std::string inlineValue;
    bool inlineAssignment = false;

    size_t eqPos = cmd.find('=');

    if (eqPos != std::string::npos) {
        std::string possibleName = cmd.substr(0, eqPos);

        if (CVarPrefix::IsValid(possibleName)) {
            inlineAssignment = true;
            inlineValue = cmd.substr(eqPos + 1);
            cmd = possibleName;
        }
    }

    // ---------- CVar ----------
    if (CVarPrefix::IsValid(cmd)) {
        CVar* cv = CVarRegistry::Get().Find(cmd);

        if (!cv) {
            FROS_LOG_WARN(
                "CVar '%s' not registered. Try 'list_cvars'.",
                cmd.c_str()
            );
            return;
        }

        std::string value;

        if (inlineAssignment) {
            value = inlineValue;
        }

        size_t argStart = 0;

        if (!inlineAssignment && !args.empty()) {
            // Поддержка: variable = value
            if (args[0] == "=") {
                argStart = 1;
            }
            // Поддержка: variable =value
            else if (!args[0].empty() && args[0][0] == '=') {
                value = args[0].substr(1);
                argStart = 1;
            }
        }

        // Собираем значение, в том числе для String CVar.
        for (size_t i = argStart; i < args.size(); ++i) {
            if (!value.empty())
                value += " ";

            value += args[i];
        }

        trim(value);

        // Если значения нет — просто показываем текущее.
        if (value.empty()) {
            FROS_LOG_CRITICAL(
                "%s = %s   // %s",
                cv->Name.c_str(),
                cv->GetValueString().c_str(),
                cv->Description.c_str()
            );
        }
        else {
            cv->SetFromString(value);

            FROS_LOG_CRITICAL(
                "%s = %s",
                cv->Name.c_str(),
                cv->GetValueString().c_str()
            );
        }

        return;
    }

    // ---------- Commands ----------
    for (const auto& kv : CommandRegistry()) {
        if (kv.first == cmd) {
            kv.second.callback(args, *this);
            return;
        }
    }

    FROS_LOG_WARN(
        "Unknown command or CVar: '%s'. Type 'help'.",
        cmd.c_str()
    );
}

void ConsolePanel::SubmitCurrentInput() {
    std::string cmd(m_InputBuf);
    m_InputBuf[0] = '\0';
    if (cmd.empty()) return;
    if (m_History.empty() || m_History.back() != cmd) m_History.push_back(cmd);
    m_HistoryPos = (int)m_History.size();
    FROS_LOG_CMD("> %s", cmd.c_str());
    Execute(cmd);
}

void ConsolePanel::Draw() {
    ImGui::Begin("Console");

    ImGuiIO& io = ImGui::GetIO();

    if (ImGui::Button("Clear")) {
        FrosLogger::Get().Clear();
        m_LastLogCount = (size_t)-1;
    }

    ImGui::SameLine();

    bool forceScrollToBottom = false;

    if (ImGui::Checkbox("Auto-scroll", &m_AutoScroll)) {
        forceScrollToBottom = m_AutoScroll;
        m_ScrollPausedByUser = !m_AutoScroll;
    }

    ImGui::SameLine();

    ImGui::TextDisabled(
        "| %d messages",
        (int)FrosLogger::Get().GetEntriesSnapshot().size()
    );

    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();

    ImGui::Separator();

    float footerHeight = ImGui::GetFrameHeightWithSpacing() + 4.0f;

    bool dirty = FrosLogger::Get().ConsumeDirty();

    std::vector<LogEntry> entries;

    bool logChanged = dirty;

    if (logChanged) {
        entries = FrosLogger::Get().GetEntriesSnapshot();
    }

    // Обновляем текст только при изменении лога.
    if (logChanged) {
        m_LastLogCount = entries.size();

        std::string s;
        s.reserve(entries.size() * 64 + 16);

        for (const auto& e : entries) {
            const char* tag = "INFO";

            switch (e.level) {
            case LogLevel::Critical: tag = "CRIT"; break;
            case LogLevel::Info:     tag = "INFO"; break;
            case LogLevel::Verbose:  tag = "VERB"; break;
            case LogLevel::Warn:     tag = "WARN"; break;
            case LogLevel::Error:    tag = "ERR "; break;
            case LogLevel::Command:  tag = "CMD "; break;
            }

            s += e.time;
            s += " [";
            s += tag;
            s += "] ";
            s += e.message;
            s += "\n";
        }

        m_LogBuf.assign(s.begin(), s.end());
        m_LogBuf.push_back('\0');
    }

    if (m_LogBuf.empty())
        m_LogBuf.push_back('\0');

    ImGui::BeginChild(
        "ConsoleScroll",
        ImVec2(0, -footerHeight),
        false
    );

    // Запоминаем состояние внешней прокрутки.
    float scrollY = ImGui::GetScrollY();
    float scrollMaxY = ImGui::GetScrollMaxY();

    bool wasAtBottom = (scrollMaxY - scrollY) <= 5.0f;

    // Определяем ручную прокрутку вверх.
    bool logAreaHovered =
        ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);

    bool userScrolledUp =
        logAreaHovered &&
        (io.MouseWheel > 0.0f || scrollY < m_LastScrollY - 1.0f);

    if (userScrolledUp) {
        m_AutoScroll = false;
        m_ScrollPausedByUser = false;
        m_PendingScrollToBottom = false;
    }

    // Повторно включаем автопрокрутку,
    // когда пользователь вернулся к самому низу.
    if (!m_ScrollPausedByUser &&
        !m_AutoScroll &&
        !userScrolledUp &&
        (scrollMaxY - scrollY) <= 5.0f) {
        m_AutoScroll = true;
    }

    // Забираем запрос прокрутки с предыдущего кадра.
    bool scrollThisFrame =
        m_PendingScrollToBottom &&
        m_AutoScroll &&
        !userScrolledUp;

    m_PendingScrollToBottom = false;

    // Если лог обновился, запланируем прокрутку на следующий кадр.
    if (m_AutoScroll &&
        !userScrolledUp &&
        (forceScrollToBottom || (logChanged && wasAtBottom))) {
        m_PendingScrollToBottom = true;
    }

    // Рассчитываем высоту всего текста,
    // чтобы внутреннее поле не создавало отдельную прокрутку.
    const ImGuiStyle& style = ImGui::GetStyle();

    float textWidth = std::max(
        1.0f,
        ImGui::GetContentRegionAvail().x - style.FramePadding.x * 2.0f
    );

    float textHeight =
        ImGui::CalcTextSize(m_LogBuf.data(), nullptr, false, textWidth).y;

    textHeight = std::max(textHeight, ImGui::GetTextLineHeight());
    textHeight += style.FramePadding.y * 2.0f + 4.0f;

    // Сохраняем возможность выделять и копировать текст.
    ImGui::InputTextMultiline(
        "##ConsoleLog",
        m_LogBuf.data(),
        m_LogBuf.size(),
        ImVec2(-1.0f, textHeight),
        ImGuiInputTextFlags_ReadOnly
    );

    // Прокручиваем именно внешнее окно ConsoleScroll.
    if (scrollThisFrame) {
        ImGui::SetScrollHereY(1.0f);
    }

    m_LastScrollY = ImGui::GetScrollY();

    ImGui::EndChild();

    if (m_RefocusInput) {
        ImGui::SetKeyboardFocusHere();
        m_RefocusInput = false;
    }

    ImGui::PushItemWidth(-1.0f);

    ImGuiInputTextFlags flags =
        ImGuiInputTextFlags_EnterReturnsTrue;

    if (ImGui::InputTextWithHint(
        "##ConsoleInput",
        "> Enter command...  (help)",
        m_InputBuf,
        sizeof(m_InputBuf),
        flags
    )) {
        SubmitCurrentInput();
        m_RefocusInput = true;
    }

    m_InputActive =
        ImGui::IsItemActive() ||
        ImGui::IsItemFocused();

    ImGui::PopItemWidth();

    if (m_InputActive && !m_History.empty()) {
        if (m_HistoryPos < 0)
            m_HistoryPos = (int)m_History.size();

        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
            if (m_HistoryPos > 0) {
                --m_HistoryPos;

                strncpy_s(
                    m_InputBuf,
                    m_History[m_HistoryPos].c_str(),
                    _TRUNCATE
                );
            }
        }
        else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
            if (m_HistoryPos < (int)m_History.size() - 1) {
                ++m_HistoryPos;

                strncpy_s(
                    m_InputBuf,
                    m_History[m_HistoryPos].c_str(),
                    _TRUNCATE
                );
            }
            else {
                m_HistoryPos = (int)m_History.size();
                m_InputBuf[0] = '\0';
            }
        }
    }

    ImGui::End();
}