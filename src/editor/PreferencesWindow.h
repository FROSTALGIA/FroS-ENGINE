#pragma once
#include <imgui.h>
#include <string>
#include "core/Logger.h"

class PreferencesWindow {
public:
    bool Open = false;
    int ActiveTab = 0; // 0 Interface,1 Viewport,2 Lights,3 Editing,4 Themes,5 Layouts
    int PendingLayout = -1;

    void Draw() {
        if (!Open) return;
        ImGui::SetNextWindowSize(ImVec2(760, 520), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(ImGui::GetMainViewport()->WorkPos.x + 140,
            ImGui::GetMainViewport()->WorkPos.y + 90), ImGuiCond_FirstUseEver);
        ImGui::Begin("Options", &Open, ImGuiWindowFlags_NoDocking);

        ImGui::BeginChild("PrefSidebar", ImVec2(170, 0), true);
        static const char* cats[] = {
            "Interface", "Viewport", "Lights", "Editing", "Themes", "Layouts (Dock)"
        };
        for (int i = 0; i < IM_ARRAYSIZE(cats); ++i) {
            bool sel = (ActiveTab == i);
            if (sel) {
                ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.247f, 0.549f, 0.529f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.28f, 0.60f, 0.58f, 1.0f));
            }
            if (ImGui::Selectable(cats[i], sel, 0, ImVec2(0, 26))) ActiveTab = i;
            if (sel) ImGui::PopStyleColor(2);
        }
        ImGui::EndChild();

        ImGui::SameLine();
        ImGui::BeginChild("PrefContent", ImVec2(0, 0), true);

        if (ActiveTab == 5) {
            ImGui::TextWrapped("Layout presets (DockBuilder):");
            ImGui::Spacing();
            struct Preset { const char* name; const char* desc; int id; };
            static const Preset presets[] = {
                { "Default (FroS)",  "Hierarchy left, Inspector right, Assets/Console bottom.", 0 },
                { "Swapped", "Hierarchy <-> Inspector swapped.", 1 },
                { "Unity Style",     "Hierarchy left, Project/Console bottom, Inspector right.", 2 },
                { "CryEngine 3",     "Hierarchy left, Inspector right, Assets/Console bottom.", 3 },
                { "Unreal Style",    "Assets left, Hierarchy/Inspector right, Console bottom.", 4 },
            };
            for (int i = 0; i < IM_ARRAYSIZE(presets); ++i) {
                ImGui::PushID(i);
                if (ImGui::Button(presets[i].name, ImVec2(170, 32))) {
                    PendingLayout = presets[i].id;
                    FROS_LOG_INFO("Layout preset selected: %s", presets[i].name);
                }
                ImGui::SameLine();
                ImGui::TextWrapped("%s", presets[i].desc);
                ImGui::PopID();
                ImGui::Spacing();
            }
            ImGui::Separator();
            ImGui::TextDisabled("WIP: custom layouts save/load later.");
        }
        else {
            ImGui::Dummy(ImVec2(0, 40));
            const char* title = "";
            switch (ActiveTab) {
            case 0: title = "Interface"; break;
            case 1: title = "Viewport"; break;
            case 2: title = "Lights"; break;
            case 3: title = "Editing"; break;
            case 4: title = "Themes"; break;
            }
            ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(title).x) * 0.5f);
            ImGui::TextColored(ImVec4(0.247f, 0.549f, 0.529f, 1.0f), "%s", title);
            ImGui::Spacing();
            ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize("WIP").x) * 0.5f);
            ImGui::Text("WIP");
            ImGui::Spacing();
            ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize("This section is under construction.").x) * 0.5f);
            ImGui::TextDisabled("This section is under construction.");
        }
        ImGui::EndChild();
        ImGui::End();
    }
};