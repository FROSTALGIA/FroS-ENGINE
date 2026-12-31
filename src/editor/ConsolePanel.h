#pragma once
#include <imgui.h>
#include <string>
#include <vector>
#include <functional>
#include <cstring>
#include "core/Logger.h"

class ConsolePanel {
public:
    using Args = std::vector<std::string>;
    using CommandCallback = std::function<void(const Args& args, ConsolePanel& console)>;

    ConsolePanel();

    static void RegisterCommand(const std::string& name,
        const std::string& description,
        CommandCallback callback);

    void Execute(const std::string& commandLine);
    void Draw();

    bool IsInputActive() const { return m_InputActive; }

private:
    struct CommandInfo {
        std::string description;
        CommandCallback callback;
    };

    static std::vector<std::pair<std::string, CommandInfo>>& CommandRegistry();

    bool m_AutoScroll = true;
    bool m_RefocusInput = false;
    bool m_InputActive = false;
    std::vector<char> m_LogBuf;
    size_t m_LastLogCount = 0;

    bool m_PendingScrollToBottom = false;
    bool m_ScrollPausedByUser = false;
    float m_LastScrollY = 0.0f;

    char m_InputBuf[512] = "";

    std::vector<std::string> m_History;
    int m_HistoryPos = -1;
    int m_SelectedLogLine = -1;   // индекс выделенной строки в логе, -1 = нет

    void SubmitCurrentInput();
    void RegisterBuiltinCommands();
};