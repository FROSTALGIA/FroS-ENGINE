#pragma once
#include <unordered_map>
#include <unordered_set>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <imgui.h>
#include <imgui_internal.h>
#include <ImGuizmo.h>
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <string>

#include "core/Config.h"
#include "core/Camera.h"
#include "core/TextureLoader.h"
#include "core/Logger.h"
#include "core/CVar.h"
#include "core/Scene.h"
#include "core/SceneIO.h"
#include "core/SoundSystem.h"
#include "core/PhysicsWorld.h"
#include "editor/ConsolePanel.h"
#include "editor/PreferencesWindow.h"
#include "core/VFS.h"

class EditorUI {
public:
    Scene m_Scene;
    DirectionalLight sunLight;

    ImGuizmo::OPERATION currentGizmoOperation = ImGuizmo::TRANSLATE;
    bool isSnapEnabled = true;
    bool gizmoWorldSpace = false;
    float snap[3] = { 0.1f, 0.1f, 0.1f };
    float snapRotate = 5.0f;
    float snapScale = 0.1f;

    int viewportWidth = 0, viewportHeight = 0;
    int gameWidth = 0, gameHeight = 0;
    float cameraSpeed = 5.0f;

    bool m_ViewportHovered = false;

    bool IsViewportHovered() const {
        return m_ViewportHovered;
    }

    bool m_ExitRequested = false;

    enum class ViewRenderMode { Lit = 0, Unlit = 1, Wireframe = 2 };
    ViewRenderMode m_ViewRenderMode = ViewRenderMode::Lit;
    bool m_ShowGrid = false;
    bool m_ShowColliders = false;

    bool IsExitRequested() const { return m_ExitRequested; }
    int GetRenderMode() const { return (int)m_ViewRenderMode; }
    bool GetShowGrid() const { return m_ShowGrid; }
    bool GetShowColliders() const { return m_ShowColliders; }

    CVar* m_CVarStats = nullptr;
    CVar* m_CVarGizmoSnap = nullptr;
    CVar* m_CVarGizmoWorld = nullptr;

    IRenderDevice* m_pDevice = nullptr;
    Camera* m_pCamera = nullptr;
    bool           m_LockSelection = false;
    char           m_HierSearch[128] = "";

    bool m_gizmoDragActive = false;
    bool m_gizmoHoverActive = false;
    bool IsGizmoDragging() const { return m_gizmoDragActive; }
    bool IsGizmoHovering() const { return m_gizmoHoverActive; }

    void Init(IRenderDevice* device) { m_pDevice = device; }
    void SetCamera(Camera* cam) { m_pCamera = cam; }

    struct AssetEntry {
        std::string name;
        std::string relPath;
        std::string ext;
    };

    std::vector<AssetEntry>    m_Assets;
    std::vector<std::string>   m_AssetFolders;
    std::string                m_SelectedAssetFolder = "All";
    std::string                m_SelectedAssetRelPath;
    char                       m_AssetSearch[128] = "";
    bool                       m_AssetsNeedRefresh = true;
    int                        m_ActiveAssetCategory = 0;

    char m_NewAssetFolderName[128] = "NewFolder";
    char m_NewAssetFileName[128] = "NewFile.txt";

    bool m_OpenCreateFolderDialog = false;
    bool m_OpenCreateFileDialog = false;

    std::string m_PendingDeleteAsset;
    bool m_PendingDeleteIsFolder = false;
    bool m_OpenDeleteAssetDialog = false;

    std::unordered_map<std::string, RefCntAutoPtr<ITexture>> m_PreviewCache;
    std::unordered_set<std::string>                          m_FailedPreviews;

    EditorUI() {
        m_CVarStats = FROS_CVAR_BOOL("rnd_stats", "Show stats HUD", true, nullptr);
        m_CVarGizmoSnap = FROS_CVAR_BOOL("gam_gizmo_snap", "Gizmo snap", true, nullptr);
        m_CVarGizmoWorld = FROS_CVAR_BOOL("gam_gizmo_world", "Gizmo world space", false, nullptr);
        if (m_CVarGizmoSnap) isSnapEnabled = m_CVarGizmoSnap->bValue;
        if (m_CVarGizmoWorld) gizmoWorldSpace = m_CVarGizmoWorld->bValue;

        m_Scene.AddObject("Floor", PrimitiveType::Floor, glm::mat4(1.0f));
        m_Scene.AddObject("Cube", PrimitiveType::Cube, glm::translate(glm::mat4(1.0f), glm::vec3(0, 1, 0)));
        m_Scene.AddDefaultPointLight();
        m_Scene.AddCamera();
        m_Scene.selectedKind = SelectionKind::Object;
        m_Scene.selectedIndex = 1;
        RegisterEditorCommands();

        ConsolePanel::RegisterCommand("ecs_setpos", "Set selected object position through ECS",
            [this](const ConsolePanel::Args& args, ConsolePanel&) {

                if (args.size() < 3) {
                    FROS_LOG_WARN("Usage: ecs_setpos x y z");
                    return;
                }

                if (m_Scene.selectedKind != SelectionKind::Object ||
                    m_Scene.selectedIndex < 0 ||
                    m_Scene.selectedIndex >= (int)m_Scene.objects.size()) {
                    FROS_LOG_WARN("ECS: select an object first.");
                    return;
                }

                try {
                    auto& object = m_Scene.objects[m_Scene.selectedIndex];

                    EntityID id = m_Scene.GetObjectEntityID(object.id);
                    entt::entity entity = m_Scene.FindEntity(id);

                    if (entity == entt::null) {
                        FROS_LOG_ERR("ECS: entity not found.");
                        return;
                    }

                    auto& transform =
                        m_Scene.GetRegistry().get<TransformComponent>(entity);

                    transform.position = glm::vec3(
                        std::stof(args[0]),
                        std::stof(args[1]),
                        std::stof(args[2])
                    );

                    transform.dirty = true;

                    FROS_LOG_INFO(
                        "ECS: Transform updated for '%s'.",
                        object.name.c_str()
                    );
                }
                catch (const std::exception& e) {
                    FROS_LOG_ERR("ecs_setpos: %s", e.what());
                }
            });

        ConsolePanel::RegisterCommand("ecs_objects", "List scene ECS entities",
            [this](const ConsolePanel::Args&, ConsolePanel&) {

                m_Scene.SyncObjectsToECS();

                auto& registry = m_Scene.GetRegistry();

                for (const auto& object : m_Scene.objects) {
                    EntityID ecsID = m_Scene.GetObjectEntityID(object.id);

                    entt::entity entity = m_Scene.FindEntity(ecsID);

                    if (entity == entt::null) {
                        FROS_LOG_ERR("ECS: Missing entity for '%s'", object.name.c_str());
                        continue;
                    }

                    const auto& id = registry.get<IDComponent>(entity);
                    const auto& tag = registry.get<TagComponent>(entity);
                    const auto& transform = registry.get<TransformComponent>(entity);

                    FROS_LOG_INFO(
                        "ECS Object: %s | Scene ID: %d | Entity ID: %llu | Position: %.2f %.2f %.2f",
                        tag.tag.c_str(),
                        object.id,
                        (unsigned long long)id.id,
                        transform.position.x,
                        transform.position.y,
                        transform.position.z
                    );
                }
            });

        ConsolePanel::RegisterCommand("ecs_test", "Test ECS", [this](const ConsolePanel::Args&, ConsolePanel&) {

            // Создаём сущность
            entt::entity entity = m_Scene.CreateEntity("ECS_Test");

            auto& registry = m_Scene.GetRegistry();

            // Проверяем наличие компонентов
            auto* id = registry.try_get<IDComponent>(entity);
            auto* tag = registry.try_get<TagComponent>(entity);
            auto* transform = registry.try_get<TransformComponent>(entity);

            if (!id || !tag || !transform) {
                FROS_LOG_WARN("ECS TEST FAILED: Missing components.");
                return;
            }

            EntityID entityID = id->id;

            // Проверяем Transform
            transform->position = glm::vec3(3.0f, 2.0f, 1.0f);

            bool transformOK =
                glm::length(glm::vec3(transform->GetMatrix()[3]) -
                    glm::vec3(3.0f, 2.0f, 1.0f)) < 0.001f;

            // Проверяем поиск по ID
            bool findOK = m_Scene.FindEntity(entityID) == entity;

            // Удаляем сущность
            bool destroyOK = m_Scene.DestroyEntity(entityID);

            // Проверяем, что она действительно исчезла
            bool goneOK = m_Scene.FindEntity(entityID) == entt::null;

            if (transformOK && findOK && destroyOK && goneOK) {
                FROS_LOG_INFO("ECS TEST PASSED: Create / Components / Transform / Find / Destroy.");
            }
            else {
                FROS_LOG_WARN("ECS TEST FAILED: One or more checks failed.");
            }
            });

        ConsolePanel::RegisterCommand("undo", "Undo last action", [this](const ConsolePanel::Args&, ConsolePanel&) { Undo(); });
        ConsolePanel::RegisterCommand("redo", "Redo last undone", [this](const ConsolePanel::Args&, ConsolePanel&) { Redo(); });
        ConsolePanel::RegisterCommand("copy", "Copy selected object", [this](const ConsolePanel::Args&, ConsolePanel&) { CopySelected(); });
        ConsolePanel::RegisterCommand("paste", "Paste copied object", [this](const ConsolePanel::Args&, ConsolePanel&) { Paste(); });
        ConsolePanel::RegisterCommand("duplicate", "Duplicate selected", [this](const ConsolePanel::Args&, ConsolePanel&) { Duplicate(); });
        ConsolePanel::RegisterCommand("focus", "Focus camera on selected (F)", [this](const ConsolePanel::Args&, ConsolePanel&) { FocusOnSelected(); });
        ConsolePanel::RegisterCommand("keys", "Show hotkeys", [](const ConsolePanel::Args&, ConsolePanel&) {
            FROS_LOG_INFO("---- HOTKEYS ----");
            FROS_LOG_INFO("W/A/S/D + Space/LShift + RMB   - move editor camera");
            FROS_LOG_INFO("Wheel                          - camera speed");
            FROS_LOG_INFO("G / R / S                      - Translate / Rotate / Scale");
            FROS_LOG_INFO("F                              - focus on selected");
            FROS_LOG_INFO("Delete / Escape                - delete / deselect");
            FROS_LOG_INFO("Ctrl+C / Ctrl+V                - copy / paste");
            FROS_LOG_INFO("Ctrl+D                         - duplicate");
            FROS_LOG_INFO("Ctrl+Z / Ctrl+B                - undo / redo");
            FROS_LOG_INFO("Ctrl+S / Ctrl+O                - save / load scene");
            FROS_LOG_INFO("F4                             - cycle cameras");
            FROS_LOG_INFO("F11                            - fullscreen");
            FROS_LOG_INFO("F9                             - lock / unlock selection");
            });
    }

    Scene& GetScene() { return m_Scene; }
    bool IsTextInputActive() const { return m_Console.IsInputActive() || ImGui::GetIO().WantTextInput; }
    ConsolePanel& GetConsole() { return m_Console; }

    void StartPlay() {
        if (m_Scene.playState == PlayState::Stopped) {
            m_Scene.savedModels.clear();
            m_Scene.savedVelocities.clear();
            for (auto& o : m_Scene.objects) {
                m_Scene.savedModels.push_back(o.model);
                m_Scene.savedVelocities.push_back(o.physics.velocity);
                o.physics.bodyId = PhysicsWorld::Get().CreateBody(o);
            }
            m_Scene.playState = PlayState::Playing;
            FROS_LOG_INFO("Play mode: START (Jolt bodies created)");
        }
        else if (m_Scene.playState == PlayState::Paused) {

            for (auto& o : m_Scene.objects) {

                if (o.physics.bodyId == UINT32_MAX) {
                    o.physics.bodyId = PhysicsWorld::Get().CreateBody(o);
                }
                else {
                    PhysicsWorld::Get().SetBodyTransform(
                        o.physics.bodyId,
                        o.model
                    );
                }
            }

            m_Scene.playState = PlayState::Playing;

            FROS_LOG_INFO("Play mode: RESUME (scene transforms synchronized)");
        }
    }

    void PausePlay() {
        if (m_Scene.playState == PlayState::Playing) {
            m_Scene.playState = PlayState::Paused;
            FROS_LOG_INFO("Play mode: PAUSE");
        }
    }

    void StopPlay() {
        if (m_Scene.playState == PlayState::Stopped) return;

        for (auto& o : m_Scene.objects) {
            if (o.physics.bodyId != UINT32_MAX) {
                PhysicsWorld::Get().DestroyBody(o.physics.bodyId);
                o.physics.bodyId = UINT32_MAX;
            }
        }

        if (m_Scene.savedModels.size() == m_Scene.objects.size()) {
            for (size_t i = 0; i < m_Scene.objects.size(); ++i) {
                m_Scene.objects[i].model = m_Scene.savedModels[i];
                m_Scene.objects[i].physics.velocity = m_Scene.savedVelocities[i];
            }
        }
        m_Scene.savedModels.clear();
        m_Scene.savedVelocities.clear();
        m_Scene.playState = PlayState::Stopped;
        FROS_LOG_INFO("Play mode: STOP");
    }

    static bool FrosButton(const char* label, bool active = false, const ImVec2& size = ImVec2(0, 0)) {
        ImGuiStyle& style = ImGui::GetStyle();
        ImVec2 ls = ImGui::CalcTextSize(label, nullptr, true);
        ImVec2 bs = size;
        if (bs.x <= 0) bs.x = ls.x + style.FramePadding.x * 2;
        if (bs.y <= 0) bs.y = ls.y + style.FramePadding.y * 2;
        ImVec2 pos = ImGui::GetCursorScreenPos();
        bool pressed = ImGui::InvisibleButton(label, bs);
        bool hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p1(pos.x + bs.x, pos.y + bs.y);
        ImU32 tc, bc, brc;
        if (held) { tc = IM_COL32(48, 108, 104, 255); bc = IM_COL32(34, 78, 76, 255); brc = IM_COL32(63, 140, 135, 255); }
        else if (active) { tc = IM_COL32(56, 126, 121, 255); bc = IM_COL32(38, 88, 85, 255); brc = IM_COL32(80, 175, 169, 255); }
        else if (hovered) { tc = IM_COL32(60, 70, 77, 255); bc = IM_COL32(44, 52, 58, 255); brc = IM_COL32(52, 64, 70, 255); }
        else { tc = IM_COL32(47, 56, 62, 255); bc = IM_COL32(35, 42, 47, 255); brc = IM_COL32(20, 25, 28, 255); }
        dl->AddRectFilledMultiColor(pos, p1, tc, tc, bc, bc);
        dl->AddLine(ImVec2(pos.x + 1, pos.y + 1), ImVec2(p1.x - 1, pos.y + 1), IM_COL32(255, 255, 255, 16), 1.0f);
        dl->AddRect(pos, p1, brc, 0, 0, 1.0f);
        ImVec2 tp(pos.x + (bs.x - ls.x) * 0.5f, pos.y + (bs.y - ls.y) * 0.5f);
        dl->AddText(tp, (active || held) ? IM_COL32(235, 245, 244, 255) : IM_COL32(200, 210, 215, 255), label);
        return pressed;
    }

    static void ApplyFroSStyle() {
        ImGuiStyle& s = ImGui::GetStyle(); ImVec4* c = s.Colors;
        s.WindowRounding = s.ChildRounding = s.FrameRounding = s.PopupRounding = s.ScrollbarRounding = s.GrabRounding = s.TabRounding = 0.0f;
        s.WindowBorderSize = s.ChildBorderSize = s.FrameBorderSize = s.TabBorderSize = 1.0f;
        s.WindowPadding = ImVec2(8, 8); s.FramePadding = ImVec2(8, 4); s.ItemSpacing = ImVec2(6, 6);
        c[ImGuiCol_WindowBg] = ImVec4(0.09f, 0.11f, 0.122f, 1); c[ImGuiCol_ChildBg] = ImVec4(0.078f, 0.094f, 0.102f, 1);
        c[ImGuiCol_PopupBg] = ImVec4(0.078f, 0.094f, 0.102f, 0.98f); c[ImGuiCol_MenuBarBg] = ImVec4(0.078f, 0.094f, 0.102f, 1);
        c[ImGuiCol_Text] = ImVec4(0.78f, 0.82f, 0.84f, 1); c[ImGuiCol_TextDisabled] = ImVec4(0.302f, 0.345f, 0.369f, 1);
        c[ImGuiCol_Border] = ImVec4(0.11f, 0.14f, 0.16f, 1); c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_Separator] = ImVec4(0.145f, 0.176f, 0.192f, 1);
        c[ImGuiCol_SeparatorHovered] = ImVec4(0.247f, 0.549f, 0.529f, 0.8f); c[ImGuiCol_SeparatorActive] = ImVec4(0.247f, 0.549f, 0.529f, 1);
        c[ImGuiCol_TitleBg] = ImVec4(0.078f, 0.094f, 0.102f, 1); c[ImGuiCol_TitleBgActive] = ImVec4(0.145f, 0.176f, 0.192f, 1);
        c[ImGuiCol_TitleBgCollapsed] = ImVec4(0.078f, 0.094f, 0.102f, 0.8f);
        c[ImGuiCol_Tab] = ImVec4(0.09f, 0.11f, 0.122f, 1); c[ImGuiCol_TabHovered] = ImVec4(0.18f, 0.22f, 0.24f, 1);
        c[ImGuiCol_TabActive] = ImVec4(0.145f, 0.176f, 0.192f, 1); c[ImGuiCol_TabUnfocused] = ImVec4(0.078f, 0.094f, 0.102f, 1);
        c[ImGuiCol_TabUnfocusedActive] = ImVec4(0.11f, 0.13f, 0.15f, 1);
        c[ImGuiCol_FrameBg] = ImVec4(0.051f, 0.063f, 0.071f, 1); c[ImGuiCol_FrameBgHovered] = ImVec4(0.085f, 0.105f, 0.115f, 1);
        c[ImGuiCol_FrameBgActive] = ImVec4(0.247f, 0.549f, 0.529f, 0.35f);
        c[ImGuiCol_Button] = ImVec4(0.157f, 0.188f, 0.208f, 1); c[ImGuiCol_ButtonHovered] = ImVec4(0.21f, 0.25f, 0.27f, 1);
        c[ImGuiCol_ButtonActive] = ImVec4(0.247f, 0.549f, 0.529f, 1);
        c[ImGuiCol_CheckMark] = ImVec4(0.247f, 0.549f, 0.529f, 1);
        c[ImGuiCol_SliderGrab] = ImVec4(0.247f, 0.549f, 0.529f, 1); c[ImGuiCol_SliderGrabActive] = ImVec4(0.33f, 0.68f, 0.66f, 1);
        c[ImGuiCol_Header] = ImVec4(0.145f, 0.176f, 0.192f, 1); c[ImGuiCol_HeaderHovered] = ImVec4(0.19f, 0.23f, 0.25f, 1);
        c[ImGuiCol_HeaderActive] = ImVec4(0.247f, 0.549f, 0.529f, 0.7f);
        c[ImGuiCol_ScrollbarBg] = ImVec4(0.051f, 0.063f, 0.071f, 1); c[ImGuiCol_ScrollbarGrab] = ImVec4(0.157f, 0.188f, 0.208f, 1);
        c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.22f, 0.26f, 0.28f, 1); c[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.247f, 0.549f, 0.529f, 1);
        c[ImGuiCol_DockingPreview] = ImVec4(0.247f, 0.549f, 0.529f, 0.7f); c[ImGuiCol_DockingEmptyBg] = ImVec4(0.078f, 0.094f, 0.102f, 1);
        c[ImGuiCol_DragDropTarget] = ImVec4(0.247f, 0.549f, 0.529f, 0.90f);
    }

    void Draw(
        const glm::mat4& view,
        const glm::mat4& proj,
        ImTextureID viewportTex,
        ImTextureID gameTex,
        bool isRightMouseDown
    )
    {
        m_ViewportHovered = false;

        ImGuiIO& io = ImGui::GetIO();
        ImGuiViewport* vp = ImGui::GetMainViewport();
        if (vp->WorkSize.x <= 1.0f || vp->WorkSize.y <= 1.0f) return;
        float toolbarHeight = ImGui::GetFrameHeight() + 24.0f;
        if (vp->WorkSize.y <= toolbarHeight) return;

        // Menu
        if (ImGui::BeginMainMenuBar()) {
            if (ImGui::BeginMenu("File")) {
                if (ImGui::MenuItem("New Scene", "Ctrl+N")) {
                    PushUndo();
                    for (auto& o : m_Scene.objects) {
                        if (o.physics.bodyId != UINT32_MAX)
                            PhysicsWorld::Get().DestroyBody(o.physics.bodyId);
                    }
                    m_Scene.objects.clear();
                    m_Scene.pointLights.clear();
                    m_Scene.spotLights.clear();
                    m_Scene.areaLights.clear();
                    m_Scene.cameras.clear();
                    m_Scene.activeCameraIndex = -1;
                    m_Scene.nextId = 1;
                    m_Scene.selectedKind = SelectionKind::None;
                    m_Scene.selectedIndex = -1;
                    m_Scene.playState = PlayState::Stopped;
                    m_Scene.savedModels.clear();
                    m_Scene.savedVelocities.clear();
                    sunLight = DirectionalLight();
                    m_Scene.AddCamera();
                    FROS_LOG_INFO("New Scene created.");
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Save Scene", "Ctrl+S")) SceneIO::Save(m_Scene, sunLight, "scene.fros");
                if (ImGui::MenuItem("Load Scene", "Ctrl+O")) { PushUndo(); SceneIO::Load(m_Scene, sunLight, "scene.fros"); }
                ImGui::Separator();
                if (ImGui::MenuItem("Pack Game Data...")) {
                    bool comp = true;
                    bool enc = false;

                    if (auto* cv = CVarRegistry::Get().Find("res_PackCompression"))
                        comp = cv->bValue;

                    if (auto* cv = CVarRegistry::Get().Find("res_PackEncrypt"))
                        enc = cv->bValue;

                    std::string out = EngineConfig::PathToUtf8(
                        EngineConfig::GetGameSDKDir() / "game_data.glfut"
                    );

                    if (VFS::Get().PackFolder("", out, comp, enc)) {
                        FROS_LOG_INFO("VFS: refreshing mounted resources after packaging.");
                        VFS::Get().Reload();
                    }
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Exit")) {
                    m_ExitRequested = true;
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Edit")) {
                if (ImGui::MenuItem("Options...")) { m_Preferences.Open = true; m_Preferences.ActiveTab = 0; }
                if (ImGui::MenuItem("Layouts")) { m_Preferences.Open = true; m_Preferences.ActiveTab = 5; }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Add")) {
                if (ImGui::BeginMenu("Primitives")) {
                    if (ImGui::MenuItem("Cube"))     AddPrimitive(PrimitiveType::Cube, "Cube");
                    if (ImGui::MenuItem("Sphere"))   AddPrimitive(PrimitiveType::Sphere, "Sphere");
                    if (ImGui::MenuItem("Cylinder")) AddPrimitive(PrimitiveType::Cylinder, "Cylinder");
                    if (ImGui::MenuItem("Capsule"))  AddPrimitive(PrimitiveType::Capsule, "Capsule");
                    if (ImGui::MenuItem("Cone"))     AddPrimitive(PrimitiveType::Cone, "Cone");
                    if (ImGui::MenuItem("Plane"))    AddPrimitive(PrimitiveType::Plane, "Plane");
                    ImGui::EndMenu();
                }

                if (ImGui::BeginMenu("Lights")) {
                    if (ImGui::MenuItem("Point Light")) {
                        m_Scene.AddDefaultPointLight();
                        m_Scene.selectedKind = SelectionKind::PointLight;
                        m_Scene.selectedIndex = (int)m_Scene.pointLights.size() - 1;
                    }
                    if (ImGui::MenuItem("Spot Light")) {
                        m_Scene.AddDefaultSpotLight();
                        m_Scene.selectedKind = SelectionKind::SpotLight;
                        m_Scene.selectedIndex = (int)m_Scene.spotLights.size() - 1;
                    }
                    if (ImGui::MenuItem("Area Light")) {
                        m_Scene.AddDefaultAreaLight();
                        m_Scene.selectedKind = SelectionKind::AreaLight;
                        m_Scene.selectedIndex = (int)m_Scene.areaLights.size() - 1;
                    }
                    ImGui::EndMenu();
                }

                if (ImGui::MenuItem("Camera")) {
                    int ci = m_Scene.AddCamera();
                    m_Scene.selectedKind = SelectionKind::Camera;
                    m_Scene.selectedIndex = ci;
                }

                ImGui::EndMenu();
            } // Add ЗАКОНЧИЛОСЬ ЗДЕСЬ

            if (ImGui::BeginMenu("Tools")) {
                if (ImGui::MenuItem("Local", nullptr, !gizmoWorldSpace)) {
                    gizmoWorldSpace = false;
                    if (m_CVarGizmoWorld) m_CVarGizmoWorld->bValue = false;
                }

                if (ImGui::MenuItem("World", nullptr, gizmoWorldSpace)) {
                    gizmoWorldSpace = true;
                    if (m_CVarGizmoWorld) m_CVarGizmoWorld->bValue = true;
                }

                ImGui::Separator();

                if (ImGui::BeginMenu("Move Step")) {
                    const float values[] = { 0.1f, 0.25f, 0.5f, 1.0f, 2.0f };
                    const char* labels[] = { "0.10", "0.25", "0.50", "1.00", "2.00" };

                    for (int i = 0; i < 5; ++i) {
                        if (ImGui::MenuItem(labels[i], nullptr,
                            std::abs(snap[0] - values[i]) < 0.001f)) {
                            snap[0] = snap[1] = snap[2] = values[i];
                        }
                    }

                    ImGui::EndMenu();
                }

                if (ImGui::BeginMenu("Rotate Step")) {
                    const float values[] = { 1.0f, 5.0f, 10.0f, 15.0f, 30.0f };
                    const char* labels[] = { "1 deg", "5 deg", "10 deg", "15 deg", "30 deg" };

                    for (int i = 0; i < 5; ++i) {
                        if (ImGui::MenuItem(labels[i], nullptr,
                            std::abs(snapRotate - values[i]) < 0.001f)) {
                            snapRotate = values[i];
                        }
                    }

                    ImGui::EndMenu();
                }

                if (ImGui::BeginMenu("Scale Step")) {
                    const float values[] = { 0.05f, 0.1f, 0.25f, 0.5f, 1.0f };
                    const char* labels[] = { "0.05", "0.10", "0.25", "0.50", "1.00" };

                    for (int i = 0; i < 5; ++i) {
                        if (ImGui::MenuItem(labels[i], nullptr,
                            std::abs(snapScale - values[i]) < 0.001f)) {
                            snapScale = values[i];
                        }
                    }

                    ImGui::EndMenu();
                }

                if (ImGui::BeginMenu("Camera Speed")) {
                    const float values[] = { 0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 20.0f };
                    const char* labels[] = { "0.5", "1", "2", "5", "10", "20" };

                    for (int i = 0; i < 6; ++i) {
                        bool selected = m_pCamera &&
                            std::abs(m_pCamera->Speed - values[i]) < 0.2f;

                        if (ImGui::MenuItem(labels[i], nullptr, selected) && m_pCamera) {
                            m_pCamera->Speed = values[i];
                        }
                    }

                    ImGui::EndMenu();
                }

                ImGui::EndMenu();
            }

            if (ImGui::BeginMenu("View")) {
                if (ImGui::MenuItem("Editor", nullptr, m_Scene.activeCameraIndex == -1))
                    m_Scene.activeCameraIndex = -1;

                for (int i = 0; i < (int)m_Scene.cameras.size(); ++i) {
                    bool sel = (m_Scene.activeCameraIndex == i);

                    if (ImGui::MenuItem(m_Scene.cameras[i].name.c_str(), nullptr, sel))
                        m_Scene.activeCameraIndex = i;
                }

                ImGui::EndMenu();
            

            }
            ImGui::EndMainMenuBar();
        }

        // Quick Tools
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x, vp->WorkPos.y));
        ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, toolbarHeight));
        ImGuiWindowFlags toolbarFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking;
        ImGui::Begin("Quick Tools", nullptr, toolbarFlags);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4, 4));
        ImGui::SetCursorPosY(12.0f);

        // Left tools
        if (FrosButton("Snap", isSnapEnabled)) {
            isSnapEnabled = !isSnapEnabled;
            if (m_CVarGizmoSnap)
                m_CVarGizmoSnap->bValue = isSnapEnabled;
        }

        // Right-aligned Play/Pause/Stop
        {
            const float btnW = 55.0f;
            const float gap = 4.0f;
            const float totalW = btnW * 3 + gap * 2;
            float rightX = ImGui::GetWindowWidth() - totalW - 12.0f;
            if (rightX > ImGui::GetCursorPosX() + 20.0f) ImGui::SameLine(rightX);
            else ImGui::SameLine();
            if (FrosButton("Play", m_Scene.playState == PlayState::Playing, ImVec2(btnW, 0))) StartPlay();
            ImGui::SameLine();
            if (FrosButton("Pause", m_Scene.playState == PlayState::Paused, ImVec2(btnW, 0))) PausePlay();
            ImGui::SameLine();
            if (FrosButton("Stop", m_Scene.playState == PlayState::Stopped, ImVec2(btnW, 0))) StopPlay();
        }

        ImGui::PopStyleVar();
        ImGui::End();

        // Dockspace
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x, vp->WorkPos.y + toolbarHeight));
        ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, vp->WorkSize.y - toolbarHeight));
        ImGui::SetNextWindowViewport(vp->ID);
        ImGuiWindowFlags host_flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBringToFrontOnFocus;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImVec2 dockspace_size(vp->WorkSize.x, vp->WorkSize.y - toolbarHeight);
        ImGui::Begin("DockSpaceHost", nullptr, host_flags);
        ImGui::PopStyleVar(3);
        ImGuiID dockspace_id = ImGui::GetID("MyDockSpace");
        ImGui::DockSpace(dockspace_id, dockspace_size, ImGuiDockNodeFlags_None);
        static bool firstTime = true;
        if (firstTime) { firstTime = false; ApplyDockLayout(dockspace_id, dockspace_size, 0, vp->Size);
        }
        if (m_Preferences.PendingLayout >= 0) {
            int p = m_Preferences.PendingLayout; m_Preferences.PendingLayout = -1;
            ApplyDockLayout(dockspace_id, dockspace_size, p, vp->Size);
        }
        ImGui::End();

        // Hierarchy
        ImGui::Begin("Hierarchy");

        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##HierSearch", "Search objects...", m_HierSearch, sizeof(m_HierSearch));
        ImGui::Separator();

        std::string hierSearch = ToLowerStr(m_HierSearch);

        if (ImGui::TreeNode("Scene")) {
            if (ImGui::TreeNode("Cameras")) {
                for (int i = 0; i < (int)m_Scene.cameras.size(); ++i) {
                    char nm[128];
                    snprintf(nm, sizeof(nm), "%s%s", m_Scene.cameras[i].name.c_str(),
                        (m_Scene.activeCameraIndex == i) ? "  (ACTIVE)" : "");
                    bool sel = (m_Scene.selectedKind == SelectionKind::Camera && m_Scene.selectedIndex == i);
                    if (ImGui::Selectable(nm, sel)) { m_Scene.selectedKind = SelectionKind::Camera; m_Scene.selectedIndex = i; }
                }
                ImGui::TreePop();
            }
            bool selSun = (m_Scene.selectedKind == SelectionKind::DirLight);
            if (ImGui::Selectable("Sun (Directional Light)", selSun)) { m_Scene.selectedKind = SelectionKind::DirLight; m_Scene.selectedIndex = -1; }

            if (ImGui::TreeNode("Point Lights")) {
                for (int i = 0; i < (int)m_Scene.pointLights.size(); ++i) {
                    char name[64]; snprintf(name, sizeof(name), "Point %d%s", i, m_Scene.pointLights[i].enabled ? "" : " (off)");
                    bool sel = (m_Scene.selectedKind == SelectionKind::PointLight && m_Scene.selectedIndex == i);
                    if (ImGui::Selectable(name, sel)) { m_Scene.selectedKind = SelectionKind::PointLight; m_Scene.selectedIndex = i; }
                }
                ImGui::TreePop();
            }
            if (ImGui::TreeNode("Spot Lights")) {
                for (int i = 0; i < (int)m_Scene.spotLights.size(); ++i) {
                    char name[64]; snprintf(name, sizeof(name), "Spot %d%s", i, m_Scene.spotLights[i].enabled ? "" : " (off)");
                    bool sel = (m_Scene.selectedKind == SelectionKind::SpotLight && m_Scene.selectedIndex == i);
                    if (ImGui::Selectable(name, sel)) { m_Scene.selectedKind = SelectionKind::SpotLight; m_Scene.selectedIndex = i; }
                }
                ImGui::TreePop();
            }
            if (ImGui::TreeNode("Area Lights")) {
                for (int i = 0; i < (int)m_Scene.areaLights.size(); ++i) {
                    char name[64]; snprintf(name, sizeof(name), "Area %d%s", i, m_Scene.areaLights[i].enabled ? "" : " (off)");
                    bool sel = (m_Scene.selectedKind == SelectionKind::AreaLight && m_Scene.selectedIndex == i);
                    if (ImGui::Selectable(name, sel)) { m_Scene.selectedKind = SelectionKind::AreaLight; m_Scene.selectedIndex = i; }
                }
                ImGui::TreePop();
            }

            if (ImGui::TreeNodeEx("Objects", ImGuiTreeNodeFlags_DefaultOpen)) {
                int shown = 0;
                for (int i = 0; i < (int)m_Scene.objects.size(); ++i) {
                    auto& obj = m_Scene.objects[i];
                    if (!hierSearch.empty() && ToLowerStr(obj.name).find(hierSearch) == std::string::npos) continue;
                    bool sel = IsObjectSelected(i);
                    ImGui::PushID(obj.id);
                    if (ImGui::Selectable(obj.name.c_str(), sel)) {
                        SelectObject(i, io.KeyCtrl || io.KeyShift);
                    }
                    // Drag & Drop на объект в Hierarchy
                    if (ImGui::BeginDragDropTarget())
                    {
                        if (const ImGuiPayload* p =
                            ImGui::AcceptDragDropPayload("FROS_ASSET"))
                        {
                            std::string rel((const char*)p->Data);
                            ApplyAssetToObject(obj, rel);
                        }

                        ImGui::EndDragDropTarget();
                    }
                    ImGui::PopID();
                    ++shown;
                }
                if (shown == 0 && !hierSearch.empty()) ImGui::TextDisabled("(no matches)");
                ImGui::TreePop();
            }
            ImGui::TreePop();
        }
        // Hierarchy Context Menu
        static char createScriptName[128] = "NewScript";
        static bool openCreateScriptPopup = false;

        if (ImGui::BeginPopupContextWindow(
            "HierarchyContextMenu",
            ImGuiPopupFlags_MouseButtonRight
        )) {
            // Создать объект
            if (ImGui::BeginMenu("Create Object...")) {

                if (ImGui::BeginMenu("Primitives")) {
                    if (ImGui::MenuItem("Cube"))
                        AddPrimitive(PrimitiveType::Cube, "Cube");
                    if (ImGui::MenuItem("Sphere"))
                        AddPrimitive(PrimitiveType::Sphere, "Sphere");
                    if (ImGui::MenuItem("Cylinder"))
                        AddPrimitive(PrimitiveType::Cylinder, "Cylinder");
                    if (ImGui::MenuItem("Capsule"))
                        AddPrimitive(PrimitiveType::Capsule, "Capsule");
                    if (ImGui::MenuItem("Cone"))
                        AddPrimitive(PrimitiveType::Cone, "Cone");
                    if (ImGui::MenuItem("Plane"))
                        AddPrimitive(PrimitiveType::Plane, "Plane");

                    ImGui::EndMenu();
                }

                if (ImGui::BeginMenu("Lights")) {
                    if (ImGui::MenuItem("Point Light")) {
                        m_Scene.AddDefaultPointLight();
                        m_Scene.selectedKind = SelectionKind::PointLight;
                        m_Scene.selectedIndex = (int)m_Scene.pointLights.size() - 1;
                    }

                    if (ImGui::MenuItem("Spot Light")) {
                        m_Scene.AddDefaultSpotLight();
                        m_Scene.selectedKind = SelectionKind::SpotLight;
                        m_Scene.selectedIndex = (int)m_Scene.spotLights.size() - 1;
                    }

                    if (ImGui::MenuItem("Area Light")) {
                        m_Scene.AddDefaultAreaLight();
                        m_Scene.selectedKind = SelectionKind::AreaLight;
                        m_Scene.selectedIndex = (int)m_Scene.areaLights.size() - 1;
                    }

                    ImGui::EndMenu();
                }

                if (ImGui::MenuItem("Camera")) {
                    int ci = m_Scene.AddCamera();
                    m_Scene.selectedKind = SelectionKind::Camera;
                    m_Scene.selectedIndex = ci;
                }

                ImGui::EndMenu();
            }

            // Создать скрипт
            if (ImGui::MenuItem("Create Script")) {
                openCreateScriptPopup = true;
            }

            ImGui::EndPopup();
        }

        // Открытие окна создания скрипта
        if (openCreateScriptPopup) {
            ImGui::OpenPopup("CreateCSharpScriptPopup");
            openCreateScriptPopup = false;
        }

        // Окно создания скрипта
        if (ImGui::BeginPopupModal(
            "CreateCSharpScriptPopup",
            nullptr,
            ImGuiWindowFlags_AlwaysAutoResize
        )) {
            ImGui::Text("Name C# Class:");
            ImGui::SetNextItemWidth(280.0f);
            ImGui::InputText("##CreateScriptName",
                createScriptName, sizeof(createScriptName));

            if (ImGui::Button("Create")) {
                std::string className = createScriptName;

                auto isLetter = [](char c) {
                    return (c >= 'A' && c <= 'Z') ||
                        (c >= 'a' && c <= 'z');
                    };

                bool validName = !className.empty();

                if (validName &&
                    !isLetter(className[0]) &&
                    className[0] != '_') {
                    validName = false;
                }

                for (char c : className) {
                    if (!isLetter(c) &&
                        !(c >= '0' && c <= '9') &&
                        c != '_') {
                        validName = false;
                        break;
                    }
                }

                if (!validName) {
                    FROS_LOG_WARN("Invalid C# class name.");
                }
                else {
                    namespace fs = std::filesystem;

                    const fs::path scriptDirectory =
                        R"(E:\TEST\FroSEngine\FroSEngine\Scripting\FroSE.ScriptCore)";

                    if (!fs::exists(scriptDirectory)) {
                        FROS_LOG_ERR("C# project directory not found.");
                    }
                    else {
                        const fs::path scriptPath =
                            scriptDirectory / (className + ".cs");

                        if (fs::exists(scriptPath)) {
                            FROS_LOG_WARN("Script already exists: %s",
                                className.c_str());
                        }
                        else {
                            std::ofstream file(
                                scriptPath,
                                std::ios::out | std::ios::trunc
                            );

                            if (!file.is_open()) {
                                FROS_LOG_ERR("Cannot create C# script.");
                            }
                            else {
                                file
                                    << "using System.Numerics;\n\n"
                                    << "namespace FroSE.ScriptCore;\n\n"
                                    << "public sealed class " << className
                                    << " : ScriptBehaviour\n"
                                    << "{\n"
                                    << "    public float Speed { get; set; } = 2.0f;\n\n"
                                    << "    public override void OnCreate()\n"
                                    << "    {\n"
                                    << "    }\n\n"
                                    << "    public override void OnUpdate(float deltaTime)\n"
                                    << "    {\n"
                                    << "        Vector3 position = Context.Position;\n"
                                    << "        position.X += Speed * deltaTime;\n"
                                    << "        Context.Position = position;\n"
                                    << "    }\n\n"
                                    << "    public override void OnDestroy()\n"
                                    << "    {\n"
                                    << "    }\n"
                                    << "}\n";

                                file.close();

                                if (!file.fail()) {
                                    FROS_LOG_INFO(
                                        "Created C# script: %s",
                                        scriptPath.string().c_str()
                                    );
                                    ImGui::CloseCurrentPopup();
                                }
                                else {
                                    FROS_LOG_ERR("Failed to write C# script.");
                                }
                            }
                        }
                    }
                }
            }

            ImGui::SameLine();

            if (ImGui::Button("Cancel")) {
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }

        ImGui::End();

        // Inspector
        ImGui::Begin("Inspector");
        if (m_Scene.selectedKind == SelectionKind::Object && m_Scene.selectedIndex >= 0 && m_Scene.selectedIndex < (int)m_Scene.objects.size()) {
            auto& obj = m_Scene.objects[m_Scene.selectedIndex];
            if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen)) {
                float t[3], r[3], s[3];
                ImGuizmo::DecomposeMatrixToComponents(glm::value_ptr(obj.model), t, r, s);
                bool ch = false;
                ch |= ImGui::DragFloat3("Position", t, 0.1f);
                TrackItemForUndo();
                ch |= ImGui::DragFloat3("Rotation", r, 0.5f);
                TrackItemForUndo();
                ch |= ImGui::DragFloat3("Scale", s, 0.1f);
                TrackItemForUndo();
                if (ch) ImGuizmo::RecomposeMatrixFromComponents(t, r, s, glm::value_ptr(obj.model));

                if (FrosButton("Focus (F)")) FocusOnSelected();
                ImGui::SameLine();
                if (FrosButton("Reset")) {
                    PushUndo();
                    obj.model = glm::translate(glm::mat4(1.0f), glm::vec3(0, 1, 0));
                }
            }
            if (ImGui::CollapsingHeader("Appearance", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::ColorEdit3("Color", glm::value_ptr(obj.color));
                char pathBuf[256];
                strncpy_s(pathBuf, obj.albedoPath.c_str(), _TRUNCATE);
                ImGui::SetNextItemWidth(-1);
                if (ImGui::InputText("##albedoPath", pathBuf, sizeof(pathBuf))) {
                    obj.albedoPath = pathBuf;
                }
                ImGui::TextDisabled("^ albedo texture (relative to Resource/)");

                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.18f, 0.20f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.28f, 0.30f, 1.0f));
                ImGui::Button("Drop texture here", ImVec2(-1, 26));
                ImGui::PopStyleColor(2);
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("FROS_ASSET")) {
                        std::string rel((const char*)p->Data);
                        ApplyAssetToObject(obj, rel);
                    }
                    ImGui::EndDragDropTarget();
                }

                ImGui::DragFloat("Roughness", &obj.roughness, 0.01f, 0.0f, 1.0f);
                ImGui::DragFloat("Metallic", &obj.metallic, 0.01f, 0.0f, 1.0f);
            }
            if (ImGui::CollapsingHeader("Physics", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Checkbox("Use Gravity", &obj.physics.useGravity);
                ImGui::Checkbox("Kinematic", &obj.physics.isKinematic);
                ImGui::DragFloat("Restitution", &obj.physics.restitution, 0.02f, 0.0f, 1.0f);

                glm::vec3 velCopy = obj.physics.velocity;
                if (ImGui::DragFloat3("Velocity", glm::value_ptr(velCopy), 0.1f,
                    -PhysicsWorld::kMaxLinearVelocity,
                    PhysicsWorld::kMaxLinearVelocity, "%.1f")) {
                    obj.physics.velocity = velCopy;
                    if (m_Scene.playState == PlayState::Playing && obj.physics.bodyId != UINT32_MAX) {
                        PhysicsWorld::Get().SetBodyVelocity(obj.physics.bodyId, obj.physics.velocity);
                    }
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Clamped to +/-%.0f m/s (Jolt default max velocity)", PhysicsWorld::kMaxLinearVelocity);
                }
                if (FrosButton("Reset Velocity")) {
                    obj.physics.velocity = glm::vec3(0.0f);
                    if (m_Scene.playState == PlayState::Playing && obj.physics.bodyId != UINT32_MAX) {
                        PhysicsWorld::Get().SetBodyVelocity(obj.physics.bodyId, glm::vec3(0.0f));
                    }
                }
            }
            if (FrosButton("Delete Object")) DeleteSelected();
        }
        else if (m_Scene.selectedKind == SelectionKind::PointLight && m_Scene.selectedIndex >= 0 && m_Scene.selectedIndex < (int)m_Scene.pointLights.size()) {
            auto& pl = m_Scene.pointLights[m_Scene.selectedIndex];
            ImGui::Text("Point Light %d", m_Scene.selectedIndex);
            ImGui::Checkbox("Enabled", &pl.enabled);
            ImGui::DragFloat3("Position", glm::value_ptr(pl.position), 0.1f);
            ImGui::ColorEdit3("Color", glm::value_ptr(pl.color));
            ImGui::DragFloat("Radius", &pl.radius, 0.1f, 0.1f, 50.0f);
            ImGui::DragFloat("Intensity", &pl.intensity, 0.05f, 0.0f, 10.0f);
            if (FrosButton("Focus (F)")) FocusOnSelected();
            ImGui::SameLine();
            if (FrosButton("Delete Light")) DeleteSelected();
        }
        else if (m_Scene.selectedKind == SelectionKind::SpotLight && m_Scene.selectedIndex >= 0 && m_Scene.selectedIndex < (int)m_Scene.spotLights.size()) {
            auto& sl = m_Scene.spotLights[m_Scene.selectedIndex];
            ImGui::Text("Spot Light %d", m_Scene.selectedIndex);
            ImGui::Checkbox("Enabled", &sl.enabled);
            ImGui::DragFloat3("Position", glm::value_ptr(sl.position), 0.1f);
            ImGui::DragFloat3("Direction", glm::value_ptr(sl.direction), 0.05f);
            ImGui::ColorEdit3("Color", glm::value_ptr(sl.color));
            ImGui::DragFloat("Radius", &sl.radius, 0.1f, 0.1f, 50.0f);
            ImGui::DragFloat("Intensity", &sl.intensity, 0.05f, 0.0f, 10.0f);
            ImGui::DragFloat("Inner Angle", &sl.innerAngle, 0.5f, 0.0f, 89.0f);
            ImGui::DragFloat("Outer Angle", &sl.outerAngle, 0.5f, 1.0f, 89.0f);
            if (sl.innerAngle > sl.outerAngle) sl.innerAngle = sl.outerAngle;
            if (FrosButton("Focus (F)")) FocusOnSelected();
            ImGui::SameLine();
            if (FrosButton("Delete Light")) DeleteSelected();
        }
        else if (m_Scene.selectedKind == SelectionKind::AreaLight && m_Scene.selectedIndex >= 0 && m_Scene.selectedIndex < (int)m_Scene.areaLights.size()) {
            auto& al = m_Scene.areaLights[m_Scene.selectedIndex];
            ImGui::Text("Area Light %d", m_Scene.selectedIndex);
            ImGui::Checkbox("Enabled", &al.enabled);
            ImGui::DragFloat3("Position", glm::value_ptr(al.position), 0.1f);
            ImGui::DragFloat3("Direction", glm::value_ptr(al.direction), 0.05f);
            ImGui::ColorEdit3("Color", glm::value_ptr(al.color));
            ImGui::DragFloat("Radius", &al.radius, 0.1f, 0.1f, 50.0f);
            ImGui::DragFloat("Intensity", &al.intensity, 0.05f, 0.0f, 10.0f);
            ImGui::DragFloat("Size", &al.size, 0.1f, 0.1f, 20.0f);
            if (FrosButton("Focus (F)")) FocusOnSelected();
            ImGui::SameLine();
            if (FrosButton("Delete Light")) DeleteSelected();
        }
        else if (m_Scene.selectedKind == SelectionKind::Camera &&
            m_Scene.selectedIndex >= 0 && m_Scene.selectedIndex < (int)m_Scene.cameras.size()) {
            auto& c = m_Scene.cameras[m_Scene.selectedIndex];
            ImGui::Text("%s", c.name.c_str());
            ImGui::DragFloat3("Position", glm::value_ptr(c.position), 0.1f);
            ImGui::DragFloat("Yaw", &c.yaw, 1.0f, -360.0f, 360.0f);
            ImGui::DragFloat("Pitch", &c.pitch, 1.0f, -89.0f, 89.0f);
            ImGui::DragFloat("FOV", &c.fov, 1.0f, 20.0f, 120.0f);
            ImGui::DragFloat("Near", &c.nearZ, 0.01f, 0.01f, 10.0f);
            ImGui::DragFloat("Far", &c.farZ, 1.0f, 10.0f, 2000.0f);
            bool isActive = (m_Scene.activeCameraIndex == m_Scene.selectedIndex);
            if (ImGui::Checkbox("Use as Main Camera", &isActive)) {
                m_Scene.activeCameraIndex = isActive ? m_Scene.selectedIndex : -1;
            }
            if (FrosButton("Look Through")) {
                m_Scene.activeCameraIndex = m_Scene.selectedIndex;
            }
            ImGui::SameLine();
            if (FrosButton("Delete Camera")) DeleteSelected();
        }
        else if (m_Scene.selectedKind == SelectionKind::DirLight) {
            ImGui::TextDisabled("Edit Sun in Environment window.");
        }
        else {
            ImGui::TextDisabled("Nothing selected.");
        }
        ImGui::End();

        // Environment window (dock with Inspector)
        ImGui::Begin("Environment");
        ImGui::TextDisabled("Sun (Directional Light)");
        ImGui::Separator();
        ImGui::DragFloat3("Direction", glm::value_ptr(sunLight.direction), 0.05f);
        ImGui::ColorEdit3("Color", glm::value_ptr(sunLight.color));
        ImGui::End();

        // Render window (dock with Inspector)
        ImGui::Begin("Render");
        ImGui::TextDisabled("Render — WIP");
        ImGui::Separator();
        ImGui::TextDisabled("Exposure / tonemap / shadow res etc. — next iteration.");
        ImGui::End();

        // Viewport
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::Begin("Viewport", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse);
        ImVec2 pos_view = ImGui::GetCursorScreenPos();
        ImVec2 size = ImGui::GetContentRegionAvail();

        if (size.x < 1) size.x = 1;
        if (size.y < 1) size.y = 1;

        viewportWidth = (int)size.x;
        viewportHeight = (int)size.y;

        if (viewportTex)
            ImGui::Image(viewportTex, size);
        else
            ImGui::Dummy(size);

        // Камера получает управление только над изображением Viewport.
        m_ViewportHovered = ImGui::IsItemHovered(); 

        // Drag & Drop на Viewport
        ImVec2 dropPos = ImGui::GetItemRectMin();
        ImVec2 dropSize = ImGui::GetItemRectSize();

        if (ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload* p =
                ImGui::AcceptDragDropPayload("FROS_ASSET"))
            {
                std::string rel((const char*)p->Data);

                ImVec2 mp = ImGui::GetMousePos();
                int picked = -1;

                DoPicking(m_Scene, view, proj, dropPos, dropSize, mp, picked);

                int target = (picked >= 0)
                    ? picked
                    : m_Scene.selectedIndex;

                if (target >= 0 && target < (int)m_Scene.objects.size())
                {
                    ApplyAssetToObject(m_Scene.objects[target], rel);

                    m_Scene.selectedKind = SelectionKind::Object;
                    m_Scene.selectedIndex = target;
                }
                else
                {
                    FROS_LOG_WARN("Drop: no object under cursor and none selected.");
                }
            }

            ImGui::EndDragDropTarget();
        }

        // View overlay toggles
        {
            ImGui::SetCursorScreenPos(ImVec2(pos_view.x + 8, pos_view.y + 8));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 3));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4, 4));
            if (FrosButton("Lit", m_ViewRenderMode == ViewRenderMode::Lit)) m_ViewRenderMode = ViewRenderMode::Lit;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Standard lit shading");
            ImGui::SameLine();
            if (FrosButton("Unlit", m_ViewRenderMode == ViewRenderMode::Unlit)) m_ViewRenderMode = ViewRenderMode::Unlit;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Base color without lighting");
            ImGui::SameLine();
            if (FrosButton("Wire", m_ViewRenderMode == ViewRenderMode::Wireframe)) m_ViewRenderMode = ViewRenderMode::Wireframe;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Wireframe overlay");
            ImGui::SameLine();
            if (FrosButton("Grid", m_ShowGrid)) m_ShowGrid = !m_ShowGrid;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Show editor grid");
            ImGui::SameLine();
            if (FrosButton("Colliders", m_ShowColliders)) m_ShowColliders = !m_ShowColliders;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Show physics wireframe");
            ImGui::PopStyleVar(2);
        }

        ImGuizmo::SetOrthographic(false);
        ImGuizmo::SetDrawlist();
        ImGuizmo::SetRect(pos_view.x, pos_view.y, size.x, size.y);

        // Hotkeys
        if (!IsTextInputActive() && !isRightMouseDown && !io.KeyCtrl && !io.KeyAlt && !io.KeyShift) {
            if (ImGui::IsKeyPressed(ImGuiKey_F9)) {
                m_LockSelection = !m_LockSelection;
                FROS_LOG_INFO("Selection lock: %s (F9)",
                    m_LockSelection ? "ON" : "OFF");
            }
            if (ImGui::IsKeyPressed(ImGuiKey_G)) currentGizmoOperation = ImGuizmo::TRANSLATE;
            if (ImGui::IsKeyPressed(ImGuiKey_R)) currentGizmoOperation = ImGuizmo::ROTATE;
            if (ImGui::IsKeyPressed(ImGuiKey_S)) currentGizmoOperation = ImGuizmo::SCALE;
            if (ImGui::IsKeyPressed(ImGuiKey_F)) FocusOnSelected();
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                m_Scene.selectedKind = SelectionKind::None;
                m_Scene.selectedIndex = -1;
                m_MultiSelected.clear();
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Delete)) DeleteSelected();
        }
        if (io.KeyCtrl && !IsTextInputActive() && !io.KeyAlt && !io.KeyShift && !isRightMouseDown) {
            if (ImGui::IsKeyPressed(ImGuiKey_S)) SceneIO::Save(m_Scene, sunLight, "scene.fros");
            if (ImGui::IsKeyPressed(ImGuiKey_O)) { PushUndo(); SceneIO::Load(m_Scene, sunLight, "scene.fros"); }
            if (ImGui::IsKeyPressed(ImGuiKey_C)) CopySelected();
            if (ImGui::IsKeyPressed(ImGuiKey_V)) Paste();
            if (ImGui::IsKeyPressed(ImGuiKey_Z)) Undo();
            if (ImGui::IsKeyPressed(ImGuiKey_B)) Redo();
            if (ImGui::IsKeyPressed(ImGuiKey_D)) Duplicate();
        }

        // Gizmo
        {
            bool calledManipulate = false;
            if (!isRightMouseDown) {
                SceneSnapshot preGizmoSnap;
                if (!m_GizmoWasUsing) preGizmoSnap = CaptureSnapshot();
                ImGuizmo::OPERATION op = currentGizmoOperation;
                if (m_Scene.selectedKind == SelectionKind::Camera ||
                    m_Scene.selectedKind == SelectionKind::SpotLight ||
                    m_Scene.selectedKind == SelectionKind::AreaLight) {
                    if (op == ImGuizmo::SCALE) op = ImGuizmo::TRANSLATE;
                }
                float* currentSnap = nullptr;
                if (isSnapEnabled) {
                    if (op == ImGuizmo::TRANSLATE) currentSnap = snap;
                    else if (op == ImGuizmo::ROTATE) currentSnap = &snapRotate;
                    else if (op == ImGuizmo::SCALE) currentSnap = &snapScale;
                }
                ImGuizmo::Style& gs = ImGuizmo::GetStyle();
                gs.Colors[ImGuizmo::DIRECTION_X] = ImVec4(0.85f, 0.25f, 0.25f, 1);
                gs.Colors[ImGuizmo::DIRECTION_Y] = ImVec4(0.25f, 0.85f, 0.25f, 1);
                gs.Colors[ImGuizmo::DIRECTION_Z] = ImVec4(0.25f, 0.40f, 0.95f, 1);
                gs.Colors[ImGuizmo::SELECTION] = ImVec4(0.247f, 0.549f, 0.529f, 1);

                if (m_Scene.selectedKind == SelectionKind::Object && m_Scene.selectedIndex >= 0 && m_Scene.selectedIndex < (int)m_Scene.objects.size()) {
                    auto& obj = m_Scene.objects[m_Scene.selectedIndex];
                    ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(proj), currentGizmoOperation,
                        gizmoWorldSpace ? ImGuizmo::WORLD : ImGuizmo::LOCAL, glm::value_ptr(obj.model), nullptr, currentSnap);
                    calledManipulate = true;
                }
                else if (m_Scene.selectedKind == SelectionKind::PointLight && m_Scene.selectedIndex >= 0 && m_Scene.selectedIndex < (int)m_Scene.pointLights.size()) {
                    auto& pl = m_Scene.pointLights[m_Scene.selectedIndex];
                    glm::mat4 m = glm::translate(glm::mat4(1.0f), pl.position);
                    ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(proj), ImGuizmo::TRANSLATE,
                        ImGuizmo::WORLD, glm::value_ptr(m), nullptr, currentSnap);
                    if (ImGuizmo::IsUsing()) pl.position = glm::vec3(m[3]);
                    calledManipulate = true;
                }
                else if (m_Scene.selectedKind == SelectionKind::SpotLight && m_Scene.selectedIndex >= 0 && m_Scene.selectedIndex < (int)m_Scene.spotLights.size()) {
                    auto& sl = m_Scene.spotLights[m_Scene.selectedIndex];
                    glm::mat4 m = MakeOrientedModel(sl.position, sl.direction);
                    ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(proj), op,
                        ImGuizmo::WORLD, glm::value_ptr(m), nullptr, currentSnap);
                    if (ImGuizmo::IsUsing()) {
                        sl.position = glm::vec3(m[3]);
                        sl.direction = ExtractForward(m);
                    }
                    calledManipulate = true;
                }
                else if (m_Scene.selectedKind == SelectionKind::AreaLight && m_Scene.selectedIndex >= 0 && m_Scene.selectedIndex < (int)m_Scene.areaLights.size()) {
                    auto& al = m_Scene.areaLights[m_Scene.selectedIndex];
                    glm::mat4 m = MakeOrientedModel(al.position, al.direction);
                    ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(proj), op,
                        ImGuizmo::WORLD, glm::value_ptr(m), nullptr, currentSnap);
                    if (ImGuizmo::IsUsing()) {
                        al.position = glm::vec3(m[3]);
                        al.direction = ExtractForward(m);
                    }
                    calledManipulate = true;
                }
                else if (m_Scene.selectedKind == SelectionKind::Camera &&
                    m_Scene.selectedIndex >= 0 && m_Scene.selectedIndex < (int)m_Scene.cameras.size() &&
                    m_Scene.activeCameraIndex != m_Scene.selectedIndex) {
                    auto& c = m_Scene.cameras[m_Scene.selectedIndex];
                    glm::mat4 m = MakeOrientedModel(c.position, c.GetForward());
                    ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(proj), op,
                        ImGuizmo::WORLD, glm::value_ptr(m), nullptr, currentSnap);
                    if (ImGuizmo::IsUsing()) {
                        c.position = glm::vec3(m[3]);
                        glm::vec3 f = ExtractForward(m);
                        c.pitch = glm::degrees(std::asin(std::clamp(f.y, -1.0f, 1.0f)));
                        c.yaw = glm::degrees(std::atan2(f.z, f.x));
                    }
                    calledManipulate = true;
                }

                if (calledManipulate) {
                    bool usingNow = ImGuizmo::IsUsing();
                    if (usingNow && !m_GizmoWasUsing) PushUndoSnapshot(preGizmoSnap);
                    m_GizmoWasUsing = usingNow;
                }
                else {
                    m_GizmoWasUsing = false;
                }
            }

            if (calledManipulate) {
                m_gizmoDragActive = ImGuizmo::IsUsing();
                m_gizmoHoverActive = ImGuizmo::IsOver();
            }
            else {
                m_gizmoDragActive = false;
                m_gizmoHoverActive = false;
            }
        }

        // Picking
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsWindowHovered() &&
            !m_gizmoDragActive && !m_gizmoHoverActive && !IsTextInputActive() && !isRightMouseDown &&
            !m_LockSelection)
        {
            ImVec2 mp = ImGui::GetMousePos();
            bool additive = io.KeyCtrl || io.KeyShift;

            int pickedPl = -1; float bestD = 16.0f;
            for (int i = 0; i < (int)m_Scene.pointLights.size(); ++i) {
                if (!m_Scene.pointLights[i].enabled) continue;
                ImVec2 sp;
                if (WorldToScreen(m_Scene.pointLights[i].position, view, proj, pos_view, size, sp)) {
                    float dx = mp.x - sp.x, dy = mp.y - sp.y;
                    float d = std::sqrt(dx * dx + dy * dy);
                    if (d < bestD) { bestD = d; pickedPl = i; }
                }
            }
            if (pickedPl >= 0) {
                m_MultiSelected.clear();
                m_Scene.selectedKind = SelectionKind::PointLight;
                m_Scene.selectedIndex = pickedPl;
            }
            else {
                int pickedSl = -1; bestD = 16.0f;
                for (int i = 0; i < (int)m_Scene.spotLights.size(); ++i) {
                    if (!m_Scene.spotLights[i].enabled) continue;
                    ImVec2 sp;
                    if (WorldToScreen(m_Scene.spotLights[i].position, view, proj, pos_view, size, sp)) {
                        float dx = mp.x - sp.x, dy = mp.y - sp.y;
                        float d = std::sqrt(dx * dx + dy * dy);
                        if (d < bestD) { bestD = d; pickedSl = i; }
                    }
                }
                if (pickedSl >= 0) {
                    m_MultiSelected.clear();
                    m_Scene.selectedKind = SelectionKind::SpotLight;
                    m_Scene.selectedIndex = pickedSl;
                }
                else {
                    int pickedAl = -1; bestD = 16.0f;
                    for (int i = 0; i < (int)m_Scene.areaLights.size(); ++i) {
                        if (!m_Scene.areaLights[i].enabled) continue;
                        ImVec2 sp;
                        if (WorldToScreen(m_Scene.areaLights[i].position, view, proj, pos_view, size, sp)) {
                            float dx = mp.x - sp.x, dy = mp.y - sp.y;
                            float d = std::sqrt(dx * dx + dy * dy);
                            if (d < bestD) { bestD = d; pickedAl = i; }
                        }
                    }
                    if (pickedAl >= 0) {
                        m_MultiSelected.clear();
                        m_Scene.selectedKind = SelectionKind::AreaLight;
                        m_Scene.selectedIndex = pickedAl;
                    }
                    else {
                        int pickedCam = -1; float bestCD = 18.0f;
                        for (int i = 0; i < (int)m_Scene.cameras.size(); ++i) {
                            if (m_Scene.activeCameraIndex == i) continue;
                            ImVec2 sp;
                            if (WorldToScreen(m_Scene.cameras[i].position, view, proj, pos_view, size, sp)) {
                                float dx = mp.x - sp.x, dy = mp.y - sp.y;
                                float d = std::sqrt(dx * dx + dy * dy);
                                if (d < bestCD) { bestCD = d; pickedCam = i; }
                            }
                        }
                        if (pickedCam >= 0) {
                            m_MultiSelected.clear();
                            m_Scene.selectedKind = SelectionKind::Camera;
                            m_Scene.selectedIndex = pickedCam;
                        }
                        else {
                            int pickedObj = -1;
                            if (DoPicking(m_Scene, view, proj, pos_view, size, mp, pickedObj, false)) {
                                SelectObject(pickedObj, additive);
                            }
                            else if (DoPicking(m_Scene, view, proj, pos_view, size, mp, pickedObj, true)) {
                                SelectObject(pickedObj, additive);
                            }
                            else if (!additive) {
                                m_MultiSelected.clear();
                                m_Scene.selectedKind = SelectionKind::None;
                                m_Scene.selectedIndex = -1;
                            }
                        }
                    }
                }
            }
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();

        // Point light markers
        for (int i = 0; i < (int)m_Scene.pointLights.size(); ++i) {
            const auto& pl = m_Scene.pointLights[i];
            if (!pl.enabled) continue;
            ImVec2 sp;
            if (!WorldToScreen(pl.position, view, proj, pos_view, size, sp)) continue;
            ImU32 col = IM_COL32((int)(pl.color.r * 255), (int)(pl.color.g * 255), (int)(pl.color.b * 255), 230);
            dl->AddCircleFilled(sp, 7.0f, col);
            dl->AddCircle(sp, 11.0f, col, 0, 1.5f);
            if (m_Scene.selectedKind == SelectionKind::PointLight && m_Scene.selectedIndex == i)
                dl->AddCircle(sp, 15.0f, IM_COL32(80, 230, 215, 255), 0, 2.0f);
        }

        // Spot light markers
        for (int i = 0; i < (int)m_Scene.spotLights.size(); ++i) {
            const auto& sl = m_Scene.spotLights[i];
            if (!sl.enabled) continue;
            ImVec2 sp;
            if (!WorldToScreen(sl.position, view, proj, pos_view, size, sp)) continue;
            ImU32 col = IM_COL32((int)(sl.color.r * 255), (int)(sl.color.g * 255), (int)(sl.color.b * 255), 230);
            dl->AddCircleFilled(sp, 6.0f, col);
            dl->AddCircle(sp, 10.0f, col, 0, 1.5f);
            glm::vec3 d = sl.direction;
            if (glm::length(d) > 1e-5f) d = glm::normalize(d);
            ImVec2 dsp;
            if (WorldToScreen(sl.position + d * 1.5f, view, proj, pos_view, size, dsp))
                dl->AddLine(sp, dsp, col, 2.0f);
            if (m_Scene.selectedKind == SelectionKind::SpotLight && m_Scene.selectedIndex == i)
                dl->AddCircle(sp, 14.0f, IM_COL32(80, 230, 215, 255), 0, 2.0f);
        }

        // Area light markers
        for (int i = 0; i < (int)m_Scene.areaLights.size(); ++i) {
            const auto& al = m_Scene.areaLights[i];
            if (!al.enabled) continue;
            ImVec2 sp;
            if (!WorldToScreen(al.position, view, proj, pos_view, size, sp)) continue;
            ImU32 col = IM_COL32((int)(al.color.r * 255), (int)(al.color.g * 255), (int)(al.color.b * 255), 230);
            dl->AddRectFilled(ImVec2(sp.x - 5, sp.y - 5), ImVec2(sp.x + 5, sp.y + 5), col);
            dl->AddRect(ImVec2(sp.x - 8, sp.y - 8), ImVec2(sp.x + 8, sp.y + 8), col, 0, 0, 1.5f);
            glm::vec3 d = al.direction;
            if (glm::length(d) > 1e-5f) d = glm::normalize(d);
            ImVec2 dsp;
            if (WorldToScreen(al.position + d * 1.5f, view, proj, pos_view, size, dsp))
                dl->AddLine(sp, dsp, col, 2.0f);
            if (m_Scene.selectedKind == SelectionKind::AreaLight && m_Scene.selectedIndex == i)
                dl->AddCircle(sp, 14.0f, IM_COL32(80, 230, 215, 255), 0, 2.0f);
        }

        // Camera markers + frustums
        for (int i = 0; i < (int)m_Scene.cameras.size(); ++i) {
            if (m_Scene.activeCameraIndex == i) continue;
            const auto& cam = m_Scene.cameras[i];
            ImVec2 camSp;
            if (WorldToScreen(cam.position, view, proj, pos_view, size, camSp)) {
                ImU32 camCol = IM_COL32(90, 200, 230, 230);
                dl->AddRectFilled(ImVec2(camSp.x - 5, camSp.y - 5), ImVec2(camSp.x + 5, camSp.y + 5), camCol);
                ImVec2 fwdSp;
                if (WorldToScreen(cam.position + cam.GetForward() * 1.2f, view, proj, pos_view, size, fwdSp))
                    dl->AddLine(camSp, fwdSp, camCol, 2.0f);
                if (m_Scene.selectedKind == SelectionKind::Camera && m_Scene.selectedIndex == i)
                    dl->AddCircle(camSp, 14.0f, IM_COL32(80, 230, 215, 255), 0, 2.0f);
            }
            float aspectCam = size.x / size.y;
            glm::mat4 camView = cam.GetViewMatrix();
            glm::mat4 camProj = glm::perspectiveRH_ZO(glm::radians(cam.fov), aspectCam, 0.2f, 3.5f);
            glm::mat4 invVP = glm::inverse(camProj * camView);
            glm::vec3 nearPts[4], farPts[4];
            glm::vec3 ndc[4] = { { -1,-1,0 },{ 1,-1,0 },{ 1,1,0 },{ -1,1,0 } };
            for (int k = 0; k < 4; ++k) {
                glm::vec4 p = invVP * glm::vec4(ndc[k], 1.0f); nearPts[k] = glm::vec3(p) / p.w;
                glm::vec4 f = invVP * glm::vec4(ndc[k].x, ndc[k].y, 1.0f, 1.0f); farPts[k] = glm::vec3(f) / f.w;
            }
            ImVec2 ns[4], fs[4]; bool nok[4], fok[4];
            for (int k = 0; k < 4; ++k) {
                nok[k] = WorldToScreen(nearPts[k], view, proj, pos_view, size, ns[k]);
                fok[k] = WorldToScreen(farPts[k], view, proj, pos_view, size, fs[k]);
            }
            ImU32 camCol2 = IM_COL32(90, 200, 230, 180);
            for (int k = 0; k < 4; ++k) {
                int j = (k + 1) % 4;
                if (nok[k] && nok[j]) dl->AddLine(ns[k], ns[j], camCol2, 1.2f);
                if (fok[k] && fok[j]) dl->AddLine(fs[k], fs[j], camCol2, 1.2f);
                if (nok[k] && fok[k]) dl->AddLine(ns[k], fs[k], camCol2, 1.2f);
            }
        }

        // Outline selected
        if (m_Scene.selectedKind == SelectionKind::Object) {
            std::vector<int> toDraw = m_MultiSelected;
            if (m_Scene.selectedIndex >= 0 &&
                std::find(toDraw.begin(), toDraw.end(), m_Scene.selectedIndex) == toDraw.end())
                toDraw.push_back(m_Scene.selectedIndex);
            for (int idx : toDraw) {
                if (idx >= 0 && idx < (int)m_Scene.objects.size()) {
                    const auto& obj = m_Scene.objects[idx];
                    if (obj.type != PrimitiveType::Floor)
                        DrawOutline(dl, pos_view, size, view, proj, obj);
                }
            }
        }

        // HUD
        if (m_CVarStats && m_CVarStats->bValue) {
            float hudW = 340.0f, hudH = 140.0f;
            ImVec2 hMin(pos_view.x + size.x - hudW - 8.0f, pos_view.y + 8.0f);
            ImVec2 hMax(hMin.x + hudW, hMin.y + hudH);
            dl->AddRectFilled(hMin, hMax, IM_COL32(10, 14, 16, 170));
            dl->AddRect(hMin, hMax, IM_COL32(40, 55, 60, 220), 0, 0, 1.0f);
            float lineH = ImGui::GetTextLineHeight() + 2.0f;
            float x = hMin.x + 8.0f, y = hMin.y + 6.0f;
            char buf[128];
            auto line = [&](const char* lbl, const char* v, ImU32 col) {
                dl->AddText(ImVec2(x, y), IM_COL32(120, 140, 145, 255), lbl);
                dl->AddText(ImVec2(x + 92.0f, y), col, v);
                y += lineH;
                };
            glm::vec3 camPos = glm::vec3(glm::inverse(view)[3]);
            snprintf(buf, sizeof(buf), "X:%.2f Y:%.2f Z:%.2f", camPos.x, camPos.y, camPos.z);
            line("CamPos:", buf, IM_COL32(200, 220, 220, 255));
            snprintf(buf, sizeof(buf), "VP %dx%d", viewportWidth, viewportHeight);
            line("Viewport:", buf, IM_COL32(200, 220, 220, 255));
            snprintf(buf, sizeof(buf), "%zu obj / %zu cams", m_Scene.objects.size(), m_Scene.cameras.size());
            line("Scene:", buf, IM_COL32(200, 220, 220, 255));
            snprintf(buf, sizeof(buf), "%.1f fps [%.2f ms]", io.Framerate, 1000.0f / (io.Framerate > 0.01f ? io.Framerate : 1.0f));
            line("FPS:", buf, IM_COL32(230, 200, 80, 255));
            snprintf(buf, sizeof(buf), "%s | Snap %s", gizmoWorldSpace ? "WORLD" : "LOCAL", isSnapEnabled ? "ON" : "OFF");
            line("Gizmo:", buf, IM_COL32(63, 140, 135, 255));
            const char* viewName = "Editor";
            if (m_Scene.activeCameraIndex >= 0 && m_Scene.activeCameraIndex < (int)m_Scene.cameras.size())
                viewName = m_Scene.cameras[m_Scene.activeCameraIndex].name.c_str();
            line("View:", viewName, IM_COL32(90, 200, 230, 255));
            snprintf(buf, sizeof(buf), "%.1f (wheel)", cameraSpeed);
            line("CamSpeed:", buf, IM_COL32(200, 220, 220, 255));
        }

        ImGui::End();
        ImGui::PopStyleVar();

        // Game window (dock with Viewport)
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::Begin("Game", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        {
            ImVec2 gsize = ImGui::GetContentRegionAvail();
            if (gsize.x < 1) gsize.x = 1; if (gsize.y < 1) gsize.y = 1;
            gameWidth = (int)gsize.x; gameHeight = (int)gsize.y;
            if (gameTex) ImGui::Image(gameTex, gsize); else ImGui::Dummy(gsize);
            if (m_Scene.activeCameraIndex < 0 || m_Scene.activeCameraIndex >= (int)m_Scene.cameras.size()) {
                ImGui::TextDisabled("No Main Camera — Game view falls back to Editor camera.");
            }
        }
        ImGui::End();
        ImGui::PopStyleVar();

        DrawAssetBrowser();
        m_Console.Draw();
        m_Preferences.Draw();
        m_Scene.SyncObjectsToECS();
    }

private:
    ConsolePanel m_Console;
    PreferencesWindow m_Preferences;

    struct SceneSnapshot {
        std::vector<SceneObject> objects;
        std::vector<PointLight> pointLights;
        std::vector<SpotLight> spotLights;
        std::vector<AreaLight> areaLights;
        std::vector<CameraEntity> cameras;
        int activeCameraIndex = -1;
        int selectedIndex = -1;
        SelectionKind selectedKind = SelectionKind::None;
        DirectionalLight sunLight;
        int nextId = 1;
    };

    std::vector<int> m_MultiSelected;

    bool IsObjectSelected(int i) const {
        if (m_Scene.selectedKind == SelectionKind::Object && m_Scene.selectedIndex == i) return true;
        return std::find(m_MultiSelected.begin(), m_MultiSelected.end(), i) != m_MultiSelected.end();
    }

    void SelectObject(int idx, bool additive) {
        if (idx < 0 || idx >= (int)m_Scene.objects.size()) return;
        if (additive) {
            auto it = std::find(m_MultiSelected.begin(), m_MultiSelected.end(), idx);
            if (it == m_MultiSelected.end()) m_MultiSelected.push_back(idx);
            else m_MultiSelected.erase(it);
        }
        else {
            m_MultiSelected.clear();
            m_MultiSelected.push_back(idx);
        }
        if (m_MultiSelected.empty()) {
            m_Scene.selectedKind = SelectionKind::None;
            m_Scene.selectedIndex = -1;
        }
        else {
            m_Scene.selectedKind = SelectionKind::Object;
            m_Scene.selectedIndex = m_MultiSelected.back();
        }
    }

    std::vector<SceneSnapshot> m_UndoStack;
    std::vector<SceneSnapshot> m_RedoStack;
    static constexpr size_t MAX_UNDO = 64;

    SceneObject m_Clipboard;
    bool m_HasClipboard = false;

    bool m_GizmoWasUsing = false;
    SceneSnapshot m_PendingInspector;

    void FocusOnSelected() {
        if (!m_pCamera) return;

        glm::vec3 center(0.0f);
        float radius = 1.0f;
        bool  found = false;
        std::string targetName = "selected";

        if (m_Scene.selectedKind == SelectionKind::Object &&
            m_Scene.selectedIndex >= 0 &&
            m_Scene.selectedIndex < (int)m_Scene.objects.size()) {
            const auto& obj = m_Scene.objects[m_Scene.selectedIndex];
            center = glm::vec3(obj.model[3]);
            glm::vec3 mn, mx; GetLocalAABB(obj.type, mn, mx);
            glm::vec3 sc(
                glm::length(glm::vec3(obj.model[0])),
                glm::length(glm::vec3(obj.model[1])),
                glm::length(glm::vec3(obj.model[2]))
            );
            radius = glm::length((mx - mn) * 0.5f * sc);
            if (radius < 0.5f) radius = 0.5f;
            targetName = obj.name;
            found = true;
        }
        else if (m_Scene.selectedKind == SelectionKind::PointLight &&
            m_Scene.selectedIndex >= 0 &&
            m_Scene.selectedIndex < (int)m_Scene.pointLights.size()) {
            center = m_Scene.pointLights[m_Scene.selectedIndex].position;
            radius = 1.0f;
            targetName = "Point Light";
            found = true;
        }
        else if (m_Scene.selectedKind == SelectionKind::SpotLight &&
            m_Scene.selectedIndex >= 0 &&
            m_Scene.selectedIndex < (int)m_Scene.spotLights.size()) {
            center = m_Scene.spotLights[m_Scene.selectedIndex].position;
            radius = 1.0f;
            targetName = "Spot Light";
            found = true;
        }
        else if (m_Scene.selectedKind == SelectionKind::AreaLight &&
            m_Scene.selectedIndex >= 0 &&
            m_Scene.selectedIndex < (int)m_Scene.areaLights.size()) {
            center = m_Scene.areaLights[m_Scene.selectedIndex].position;
            radius = 1.0f;
            targetName = "Area Light";
            found = true;
        }
        else if (m_Scene.selectedKind == SelectionKind::Camera &&
            m_Scene.selectedIndex >= 0 &&
            m_Scene.selectedIndex < (int)m_Scene.cameras.size()) {
            center = m_Scene.cameras[m_Scene.selectedIndex].position;
            radius = 1.0f;
            targetName = m_Scene.cameras[m_Scene.selectedIndex].name;
            found = true;
        }

        if (!found) {
            FROS_LOG_WARN("Focus: nothing selected.");
            return;
        }

        float dist = radius * 3.0f;
        if (dist < 2.5f) dist = 2.5f;

        glm::vec3 dir = m_pCamera->Front;
        if (glm::length(dir) < 1e-5f) dir = glm::vec3(0.0f, 0.0f, -1.0f);
        dir = glm::normalize(dir);

        m_pCamera->Position = center - dir * dist;

        glm::vec3 toTarget = glm::normalize(center - m_pCamera->Position);
        m_pCamera->Yaw = glm::degrees(std::atan2(toTarget.z, toTarget.x));
        m_pCamera->Pitch = glm::degrees(std::asin(std::clamp(toTarget.y, -1.0f, 1.0f)));
        m_pCamera->firstMouse = true;

        FROS_LOG_INFO("Focused on '%s'.", targetName.c_str());
    }

    static bool IsImageExt(const std::string& ext) {
        return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga";
    }

    static std::string ToLowerStr(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        return s;
    }

    static std::string TruncateText(const std::string& text, float maxW) {
        if (ImGui::CalcTextSize(text.c_str()).x <= maxW) return text;
        std::string out = text;
        while (out.size() > 3 && ImGui::CalcTextSize((out + "...").c_str()).x > maxW) {
            out.pop_back();
        }
        return out + "...";
    }

    void RefreshAssets() {
        m_Assets.clear();
        m_AssetFolders.clear();
        m_FailedPreviews.clear();
        m_AssetFolders.push_back("All");

        namespace fs = std::filesystem;
        auto resDir = EngineConfig::GetResourceDir();

        std::error_code ec;
        if (!fs::exists(resDir, ec) || ec) {
            m_AssetsNeedRefresh = false;
            return;
        }

        fs::recursive_directory_iterator it(resDir, fs::directory_options::skip_permission_denied, ec);
        fs::recursive_directory_iterator end;
        if (ec) {
            FROS_LOG_WARN("RefreshAssets: cannot enumerate '%s': %s",
                EngineConfig::PathToUtf8(resDir).c_str(), ec.message().c_str());
            m_AssetsNeedRefresh = false;
            return;
        }

        for (; it != end; it.increment(ec)) {
            if (ec) {
                FROS_LOG_WARN("RefreshAssets: iteration error: %s", ec.message().c_str());
                ec.clear();
                continue;
            }

            const fs::directory_entry& entry = *it;

            try {
                std::error_code relEc;
                fs::path rel = fs::relative(entry.path(), resDir, relEc);
                if (relEc) {
                    FROS_LOG_WARN("RefreshAssets: relative() failed for '%s': %s",
                        EngineConfig::PathToUtf8(entry.path()).c_str(), relEc.message().c_str());
                    continue;
                }

                std::string relStr;
                try { relStr = rel.generic_string(); }
                catch (const std::exception& ex) {
                    FROS_LOG_WARN("RefreshAssets: cannot encode path '%s': %s",
                        EngineConfig::PathToUtf8(entry.path()).c_str(), ex.what());
                    continue;
                }

                std::string low = ToLowerStr(relStr);
                if (low.rfind("shaders", 0) == 0) continue;

                std::error_code dirEc;
                bool isDir = entry.is_directory(dirEc);
                if (dirEc) {
                    dirEc.clear();
                    isDir = false;
                }

                if (isDir) {
                    m_AssetFolders.push_back(relStr);
                }
                else {
                    std::error_code regEc;
                    bool isReg = entry.is_regular_file(regEc);
                    if (regEc) {
                        FROS_LOG_WARN("RefreshAssets: is_regular_file failed for '%s': %s",
                            EngineConfig::PathToUtf8(entry.path()).c_str(), regEc.message().c_str());
                        continue;
                    }
                    if (!isReg) continue;

                    AssetEntry a;
                    try { a.name = entry.path().filename().string(); }
                    catch (const std::exception& ex) {
                        FROS_LOG_WARN("RefreshAssets: bad filename in '%s': %s",
                            EngineConfig::PathToUtf8(entry.path().parent_path()).c_str(), ex.what());
                        continue;
                    }
                    try { a.ext = ToLowerStr(entry.path().extension().string()); }
                    catch (...) { a.ext = ""; }
                    a.relPath = relStr;
                    m_Assets.push_back(a);
                }
            }
            catch (const std::exception& ex) {
                FROS_LOG_WARN("RefreshAssets: skipped entry: %s", ex.what());
            }
            catch (...) {
                FROS_LOG_WARN("RefreshAssets: skipped entry (unknown exception).");
            }
        }

        std::sort(m_AssetFolders.begin(), m_AssetFolders.end());
        std::sort(m_Assets.begin(), m_Assets.end(), [](const AssetEntry& a, const AssetEntry& b) {
            return a.relPath < b.relPath;
            });

        m_AssetsNeedRefresh = false;
        FROS_LOG_INFO("Assets refreshed: %zu files, %zu folders.", m_Assets.size(), m_AssetFolders.size() - 1);
    }

    ITextureView* GetOrLoadPreview(const std::string& relPath) {
        auto it = m_PreviewCache.find(relPath);
        if (it != m_PreviewCache.end()) {
            if (it->second)
                return it->second->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
            return nullptr;
        }
        if (m_FailedPreviews.count(relPath) || !m_pDevice) return nullptr;
        auto tex = LoadTextureThumbnailFromFile(m_pDevice, relPath, 128);
        if (!tex) {
            m_FailedPreviews.insert(relPath);
            return nullptr;
        }
        ITextureView* view = tex->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
        m_PreviewCache[relPath] = tex;
        return view;
    }

    void ApplyAssetToObject(SceneObject& obj, const std::string& relPath) {
        std::string ext;
        size_t dot = relPath.find_last_of('.');
        if (dot != std::string::npos) ext = ToLowerStr(relPath.substr(dot));

        if (IsImageExt(ext)) {
            obj.albedoPath = relPath;
            FROS_LOG_INFO("Texture '%s' applied to '%s'", relPath.c_str(), obj.name.c_str());
        }
        else if (ext == ".wav" || ext == ".flac" || ext == ".mp3" || ext == ".ogg") {
            glm::vec3 p = glm::vec3(obj.model[3]);
            SoundSystem::Play3D(relPath, p.x, p.y, p.z);
            FROS_LOG_INFO("Sound '%s' played at '%s'", relPath.c_str(), obj.name.c_str());
        }
        else if (ext == ".fros") {
            SceneIO::Load(m_Scene, sunLight, relPath);
        }
        else {
            FROS_LOG_INFO("Dropped '%s' (%s) — no handler.", relPath.c_str(), ext.c_str());
        }
    }

    bool DrawAssetTile(const AssetEntry& a, float tileW, float tileH) {
        ImGui::PushID(a.relPath.c_str());

        ImVec2 p0 = ImGui::GetCursorScreenPos();
        bool clicked = ImGui::InvisibleButton("##tile", ImVec2(tileW, tileH));
        bool hovered = ImGui::IsItemHovered();
        bool selected = (m_SelectedAssetRelPath == a.relPath);
        bool doubleClk = hovered && ImGui::IsMouseDoubleClicked(0);

        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p1(p0.x + tileW, p0.y + tileH);

        ImU32 bg = selected ? IM_COL32(40, 62, 64, 255)
            : (hovered ? IM_COL32(32, 40, 44, 255) : IM_COL32(20, 25, 28, 230));
        ImU32 border = selected ? IM_COL32(80, 230, 215, 255) : IM_COL32(45, 55, 60, 255);
        dl->AddRectFilled(p0, p1, bg, 0.0f);
        dl->AddRect(p0, p1, border, 0.0f, 0, selected ? 2.0f : 1.0f);

        float pad = 6.0f;
        float thumb = std::min(tileW - pad * 2.0f, 76.0f);
        ImVec2 t0(p0.x + (tileW - thumb) * 0.5f, p0.y + pad);
        ImVec2 t1(t0.x + thumb, t0.y + thumb);
        dl->AddRectFilled(t0, t1, IM_COL32(10, 13, 15, 255));

        if (IsImageExt(a.ext)) {
            ITextureView* tv = GetOrLoadPreview(a.relPath);
            if (tv) {
                ITexture* tex = tv->GetTexture();
                auto& d = tex->GetDesc();
                float aw = (float)d.Width, ah = (float)d.Height;
                float scale = std::min((thumb - 4.0f) / aw, (thumb - 4.0f) / ah);
                float dw = aw * scale, dh = ah * scale;
                ImVec2 d0(t0.x + (thumb - dw) * 0.5f, t0.y + (thumb - dh) * 0.5f);
                ImVec2 d1(d0.x + dw, d0.y + dh);
                dl->AddImage((ImTextureID)tv, d0, d1);
            }
            else {
                const char* err = "?";
                ImVec2 ts = ImGui::CalcTextSize(err);
                dl->AddText(ImVec2(t0.x + (thumb - ts.x) * 0.5f, t0.y + (thumb - ts.y) * 0.5f),
                    IM_COL32(160, 80, 80, 255), err);
            }
        }
        else {
            std::string label = a.ext.empty() ? "FILE" : a.ext.substr(1);
            std::transform(label.begin(), label.end(), label.begin(), [](unsigned char c) { return (char)std::toupper(c); });
            ImVec2 ts = ImGui::CalcTextSize(label.c_str());
            dl->AddText(ImVec2(t0.x + (thumb - ts.x) * 0.5f, t0.y + (thumb - ts.y) * 0.5f),
                IM_COL32(110, 140, 145, 255), label.c_str());
        }

        std::string nm = TruncateText(a.name, tileW - 6.0f);
        ImVec2 ns = ImGui::CalcTextSize(nm.c_str());
        dl->AddText(ImVec2(p0.x + (tileW - ns.x) * 0.5f, t1.y + 6.0f),
            IM_COL32(200, 215, 220, 255), nm.c_str());

        if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
            ImGui::SetDragDropPayload("FROS_ASSET", a.relPath.c_str(), a.relPath.size() + 1);
            ImGui::Text("Apply: %s", a.name.c_str());
            ImGui::EndDragDropSource();
        }

        if (clicked) m_SelectedAssetRelPath = a.relPath;

        if (ImGui::BeginPopupContextItem("##assetctx")) {
            if (ImGui::MenuItem("Apply to Selected")) {
                if (m_Scene.selectedKind == SelectionKind::Object &&
                    m_Scene.selectedIndex >= 0 &&
                    m_Scene.selectedIndex < (int)m_Scene.objects.size()) {
                    ApplyAssetToObject(m_Scene.objects[m_Scene.selectedIndex], a.relPath);
                }
                else {
                    FROS_LOG_WARN("No object selected.");
                }
            }

            if (ImGui::MenuItem("Play (if audio)"))
                SoundSystem::PlayOnce(a.relPath);

            if (ImGui::MenuItem("Load (if scene)"))
                SceneIO::Load(m_Scene, sunLight, a.relPath);

            ImGui::Separator();

            if (ImGui::MenuItem("Delete File...")) {
                QueueAssetDelete(a.relPath, false);
            }

            ImGui::EndPopup();
        }

        ImGui::PopID();
        return doubleClk;
    }

    bool IsSingleAssetName(const std::string& name) const {
        if (name.empty() || name == "." || name == "..")
            return false;

        std::filesystem::path p = std::filesystem::u8path(name);

        return !p.is_absolute() &&
            !p.has_root_name() &&
            !p.has_parent_path() &&
            p.filename() == p;
    }

    std::filesystem::path GetSelectedAssetFolderPath() const {
        namespace fs = std::filesystem;

        fs::path root = EngineConfig::GetResourceDir();

        if (m_SelectedAssetFolder == "All")
            return root;

        fs::path relative = fs::u8path(m_SelectedAssetFolder);

        if (relative.is_absolute() || relative.has_root_name())
            return {};

        for (const auto& part : relative) {
            if (part == "..")
                return {};
        }

        return (root / relative).lexically_normal();
    }

    static bool IsSafeAssetRelativePath(const std::filesystem::path& relative) {
        if (relative.empty() || relative.is_absolute() || relative.has_root_name())
            return false;

        for (const auto& part : relative) {
            if (part == "..")
                return false;
        }

        return true;
    }

    std::filesystem::path GetAssetPath(const std::string& relative) const {
        namespace fs = std::filesystem;

        fs::path rel = fs::u8path(relative);
        if (!IsSafeAssetRelativePath(rel))
            return {};

        fs::path root = EngineConfig::GetResourceDir().lexically_normal();
        fs::path target = (root / rel).lexically_normal();
        fs::path check = target.lexically_relative(root);

        if (check.empty() || *check.begin() == "..")
            return {};

        return target;
    }

    void QueueAssetDelete(const std::string& relative, bool isFolder) {
        m_PendingDeleteAsset = relative;
        m_PendingDeleteIsFolder = isFolder;
        m_OpenDeleteAssetDialog = true;
    }

    void DrawAssetCreateDialogs() {
        namespace fs = std::filesystem;

        if (m_OpenCreateFolderDialog) {
            ImGui::OpenPopup("CreateAssetFolderPopup");
            m_OpenCreateFolderDialog = false;
        }

        if (m_OpenDeleteAssetDialog) {
            ImGui::OpenPopup("ConfirmDeleteAssetPopup");
            m_OpenDeleteAssetDialog = false;
        }

        if (m_OpenCreateFileDialog) {
            ImGui::OpenPopup("CreateAssetFilePopup");
            m_OpenCreateFileDialog = false;
        }

        // Create Folder
        if (ImGui::BeginPopupModal(
            "CreateAssetFolderPopup", nullptr,
            ImGuiWindowFlags_AlwaysAutoResize)) {

            ImGui::Text("Create folder");
            ImGui::InputText(
                "Folder name",
                m_NewAssetFolderName,
                sizeof(m_NewAssetFolderName)
            );

            if (ImGui::Button("Create Folder")) {
                if (!IsSingleAssetName(m_NewAssetFolderName)) {
                    FROS_LOG_WARN("Invalid folder name.");
                }
                else {
                    fs::path parent = GetSelectedAssetFolderPath();
                    std::error_code ec;

                    if (parent.empty() || !fs::is_directory(parent, ec) || ec) {
                        FROS_LOG_ERR("Invalid Assets folder.");
                    }
                    else {
                        fs::path target =
                            parent / fs::u8path(m_NewAssetFolderName);

                        if (fs::create_directory(target, ec)) {
                            m_AssetsNeedRefresh = true;
                            FROS_LOG_INFO("Created folder: %s",
                                EngineConfig::PathToUtf8(target).c_str());
                            ImGui::CloseCurrentPopup();
                        }
                        else {
                            FROS_LOG_WARN("Cannot create folder: %s",
                                ec ? ec.message().c_str() : "already exists");
                        }
                    }
                }
            }

            ImGui::SameLine();

            if (ImGui::Button("Cancel"))
                ImGui::CloseCurrentPopup();

            ImGui::EndPopup();
        }

        // Create New File
        if (ImGui::BeginPopupModal(
            "CreateAssetFilePopup", nullptr,
            ImGuiWindowFlags_AlwaysAutoResize)) {

            ImGui::Text("Create empty file");
            ImGui::InputText(
                "File name",
                m_NewAssetFileName,
                sizeof(m_NewAssetFileName)
            );

            if (ImGui::Button("Create File")) {
                if (!IsSingleAssetName(m_NewAssetFileName)) {
                    FROS_LOG_WARN("Invalid file name.");
                }
                else {
                    fs::path parent = GetSelectedAssetFolderPath();
                    std::error_code ec;

                    if (parent.empty() || !fs::is_directory(parent, ec) || ec) {
                        FROS_LOG_ERR("Invalid Assets folder.");
                    }
                    else {
                        fs::path target =
                            parent / fs::u8path(m_NewAssetFileName);

                        if (fs::exists(target, ec) || ec) {
                            FROS_LOG_WARN("File already exists or path is invalid.");
                        }
                        else {
                            std::ofstream out(target, std::ios::binary);

                            if (!out.is_open()) {
                                FROS_LOG_ERR("Cannot create file.");
                            }
                            else {
                                out.close();

                                m_AssetsNeedRefresh = true;
                                FROS_LOG_INFO("Created file: %s",
                                    EngineConfig::PathToUtf8(target).c_str());

                                ImGui::CloseCurrentPopup();
                            }
                        }
                    }
                }
            }

            ImGui::SameLine();

            if (ImGui::Button("Cancel"))
                ImGui::CloseCurrentPopup();

            ImGui::EndPopup();
        }
        if (ImGui::BeginPopupModal(
            "ConfirmDeleteAssetPopup", nullptr,
            ImGuiWindowFlags_AlwaysAutoResize)) {

            ImGui::TextWrapped(
                "Delete %s '%s'?",
                m_PendingDeleteIsFolder ? "folder and all its contents" : "file",
                m_PendingDeleteAsset.c_str()
            );

            if (ImGui::Button("Delete", ImVec2(100, 0))) {
                namespace fs = std::filesystem;

                fs::path target = GetAssetPath(m_PendingDeleteAsset);
                std::error_code ec;
                bool deleted = false;

                if (target.empty()) {
                    FROS_LOG_ERR("Delete rejected: invalid asset path.");
                }
                else if (m_PendingDeleteIsFolder) {
                    if (fs::is_directory(target, ec) && !ec) {
                        fs::remove_all(target, ec);
                        deleted = !ec;
                    }
                }
                else {
                    if (fs::is_regular_file(target, ec) && !ec) {
                        deleted = fs::remove(target, ec);
                    }
                }

                if (deleted && !ec) {
                    FROS_LOG_INFO(
                        "Deleted %s: %s",
                        m_PendingDeleteIsFolder ? "folder" : "file",
                        m_PendingDeleteAsset.c_str()
                    );

                    if (m_PendingDeleteIsFolder &&
                        (m_SelectedAssetFolder == m_PendingDeleteAsset ||
                            m_SelectedAssetFolder.rfind(m_PendingDeleteAsset + "/", 0) == 0)) {
                        m_SelectedAssetFolder = "All";
                    }

                    m_SelectedAssetRelPath.clear();
                    m_AssetsNeedRefresh = true;
                }
                else {
                    FROS_LOG_ERR(
                        "Delete failed: %s",
                        ec ? ec.message().c_str() : "target not found or wrong type"
                    );
                }

                m_PendingDeleteAsset.clear();
                ImGui::CloseCurrentPopup();
            }

            ImGui::SameLine();

            if (ImGui::Button("Cancel", ImVec2(100, 0))) {
                m_PendingDeleteAsset.clear();
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }
    }

    void DrawAssetBrowser() {
        ImGui::Begin("Assets");

        if (ImGui::Button("Refresh")) m_AssetsNeedRefresh = true;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(180.0f);
        ImGui::InputTextWithHint("##AssetSearch", "Search...", m_AssetSearch, sizeof(m_AssetSearch));
        ImGui::SameLine();

        // Categories
        {
            const char* cats[] = { "All", "Scenes", "Models", "Materials", "Prefabs", "Scripts", "Images", "Audio" };
            ImGui::SameLine();
            ImGui::TextDisabled("|");
            ImGui::SameLine();
            for (int i = 0; i < IM_ARRAYSIZE(cats); ++i) {
                if (i > 0) ImGui::SameLine();
                bool sel = (m_ActiveAssetCategory == i);
                if (FrosButton(cats[i], sel)) m_ActiveAssetCategory = i;
            }
        }

        ImGui::Separator();

        if (m_AssetsNeedRefresh) RefreshAssets();

        ImGui::BeginChild("AssetFolders", ImVec2(150, 0), true);
        for (const auto& folder : m_AssetFolders) {
            bool sel = (m_SelectedAssetFolder == folder);
            if (sel) {
                ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.247f, 0.549f, 0.529f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.28f, 0.60f, 0.58f, 1.0f));
            }
            if (ImGui::Selectable(folder.c_str(), sel)) m_SelectedAssetFolder = folder;
            if (sel) ImGui::PopStyleColor(2);

            if (folder != "All" &&
                ImGui::BeginPopupContextItem()) {

                if (ImGui::MenuItem("Delete Folder...")) {
                    QueueAssetDelete(folder, true);
                }

                ImGui::EndPopup();
            }
        }

        if (ImGui::BeginPopupContextWindow(
            "AssetFoldersBackgroundContext",
            ImGuiPopupFlags_MouseButtonRight |
            ImGuiPopupFlags_NoOpenOverItems)) {

            if (ImGui::MenuItem("Create Folder..."))
                m_OpenCreateFolderDialog = true;

            if (ImGui::MenuItem("Create New File..."))
                m_OpenCreateFileDialog = true;

            ImGui::EndPopup();
        }

        ImGui::EndChild();

        ImGui::SameLine();

        ImGui::BeginChild("AssetGrid", ImVec2(0, 0), true);

        std::string search = ToLowerStr(m_AssetSearch);
        std::vector<const AssetEntry*> visible;
        visible.reserve(m_Assets.size());
        for (const auto& a : m_Assets) {
            if (!search.empty()) {
                if (ToLowerStr(a.name).find(search) == std::string::npos) continue;
            }
            else if (m_SelectedAssetFolder != "All") {
                if (a.relPath.rfind(m_SelectedAssetFolder, 0) != 0) continue;
            }
            if (m_ActiveAssetCategory != 0) {
                bool match = false;
                switch (m_ActiveAssetCategory) {
                case 1: match = (a.ext == ".fros"); break;
                case 2: match = (a.ext == ".fmesh" || a.ext == ".gltf" || a.ext == ".glb" || a.ext == ".obj"); break;
                case 3: match = (a.ext == ".mat" || a.ext == ".pbr"); break;
                case 4: match = (a.ext == ".fprefab"); break;
                case 5: match = (a.ext == ".lua" || a.ext == ".cs" || a.ext == ".cpp"); break;
                case 6: match = (a.ext == ".png" || a.ext == ".jpg" || a.ext == ".jpeg" || a.ext == ".bmp" || a.ext == ".tga"); break;
                case 7: match = (a.ext == ".wav" || a.ext == ".flac" || a.ext == ".mp3" || a.ext == ".ogg"); break;
                }
                if (!match) continue;
            }
            visible.push_back(&a);
        }

        if (visible.empty()) {
            ImGui::TextDisabled("No assets found.");
        }
        else {
            const float tileW = 96.0f;
            const float tileH = 116.0f;
            const float spacing = 8.0f;
            float availW = ImGui::GetContentRegionAvail().x;
            int cols = std::max(1, (int)((availW + spacing) / (tileW + spacing)));
            int col = 0;

            for (const AssetEntry* a : visible) {
                if (col > 0) ImGui::SameLine(0, spacing);
                ImVec2 cellStart = ImGui::GetCursorScreenPos();
                float offsetX = 0.0f;
                if (cols > 1) {
                    float fullColW = (availW - spacing * (cols - 1)) / cols;
                    if (fullColW > tileW) offsetX = (fullColW - tileW) * 0.5f;
                }
                ImGui::SetCursorScreenPos(ImVec2(cellStart.x + offsetX, cellStart.y));

                bool dbl = DrawAssetTile(*a, tileW, tileH);
                if (dbl) {
                    if (m_Scene.selectedKind == SelectionKind::Object &&
                        m_Scene.selectedIndex >= 0 &&
                        m_Scene.selectedIndex < (int)m_Scene.objects.size()) {
                        ApplyAssetToObject(m_Scene.objects[m_Scene.selectedIndex], a->relPath);
                    }
                    else if (IsImageExt(a->ext)) {
                        FROS_LOG_WARN("No object selected — texture not applied.");
                    }
                    else if (a->ext == ".wav" || a->ext == ".flac" || a->ext == ".mp3" || a->ext == ".ogg") {
                        SoundSystem::PlayOnce(a->relPath);
                    }
                    else if (a->ext == ".fros") {
                        SceneIO::Load(m_Scene, sunLight, a->relPath);
                    }
                }

                col++;
                if (col >= cols) col = 0;
            }
            if (ImGui::BeginPopupContextWindow(
                "AssetGridBackgroundContext",
                ImGuiPopupFlags_MouseButtonRight |
                ImGuiPopupFlags_NoOpenOverItems)) {

                if (ImGui::MenuItem("Create Folder..."))
                    m_OpenCreateFolderDialog = true;

                if (ImGui::MenuItem("Create New File..."))
                    m_OpenCreateFileDialog = true;

                ImGui::EndPopup();
            }
        }

        ImGui::EndChild();

        DrawAssetCreateDialogs();

        ImGui::End();
    }

    static glm::mat4 MakeOrientedModel(const glm::vec3& pos, const glm::vec3& forward) {
        glm::vec3 f = forward;
        if (glm::length(f) < 1e-5f) f = glm::vec3(0, 0, -1);
        f = glm::normalize(f);
        glm::vec3 up = glm::vec3(0, 1, 0);
        if (glm::abs(glm::dot(f, up)) > 0.99f) up = glm::vec3(0, 0, 1);
        glm::mat4 viewM = glm::lookAt(pos, pos + f, up);
        return glm::inverse(viewM);
    }

    static glm::vec3 ExtractForward(const glm::mat4& model) {
        glm::vec3 back = glm::vec3(model[2]);
        if (glm::length(back) < 1e-5f) return glm::vec3(0, 0, -1);
        return -glm::normalize(back);
    }

    void DeleteSelected() {
        if (m_Scene.selectedKind == SelectionKind::None) return;
        PushUndo();
        switch (m_Scene.selectedKind) {
        case SelectionKind::Object: {
            std::vector<int> del = m_MultiSelected;
            if (m_Scene.selectedIndex >= 0) del.push_back(m_Scene.selectedIndex);
            std::sort(del.begin(), del.end());
            del.erase(std::unique(del.begin(), del.end()), del.end());
            std::sort(del.begin(), del.end(), std::greater<int>());
            for (int idx : del) {
                if (idx >= 0 && idx < (int)m_Scene.objects.size()) {
                    auto& obj = m_Scene.objects[idx];
                    if (obj.physics.bodyId != UINT32_MAX)
                        PhysicsWorld::Get().DestroyBody(obj.physics.bodyId);
                    FROS_LOG_INFO("Deleted object: %s", obj.name.c_str());
                    m_Scene.objects.erase(m_Scene.objects.begin() + idx);
                }
            }
            m_MultiSelected.clear();
            break;
        }
        case SelectionKind::PointLight:
            if (m_Scene.selectedIndex >= 0 && m_Scene.selectedIndex < (int)m_Scene.pointLights.size())
                m_Scene.pointLights.erase(m_Scene.pointLights.begin() + m_Scene.selectedIndex);
            break;
        case SelectionKind::SpotLight:
            if (m_Scene.selectedIndex >= 0 && m_Scene.selectedIndex < (int)m_Scene.spotLights.size())
                m_Scene.spotLights.erase(m_Scene.spotLights.begin() + m_Scene.selectedIndex);
            break;
        case SelectionKind::AreaLight:
            if (m_Scene.selectedIndex >= 0 && m_Scene.selectedIndex < (int)m_Scene.areaLights.size())
                m_Scene.areaLights.erase(m_Scene.areaLights.begin() + m_Scene.selectedIndex);
            break;
        case SelectionKind::Camera:
            if (m_Scene.selectedIndex >= 0 && m_Scene.selectedIndex < (int)m_Scene.cameras.size()) {
                int idx = m_Scene.selectedIndex;
                m_Scene.cameras.erase(m_Scene.cameras.begin() + idx);
                if (m_Scene.activeCameraIndex == idx) m_Scene.activeCameraIndex = -1;
                else if (m_Scene.activeCameraIndex > idx) --m_Scene.activeCameraIndex;
            }
            break;
        default: break;
        }
        m_Scene.selectedKind = SelectionKind::None;
        m_Scene.selectedIndex = -1;
    }

    SceneSnapshot CaptureSnapshot() const {
        SceneSnapshot s;
        s.objects = m_Scene.objects;
        s.pointLights = m_Scene.pointLights;
        s.spotLights = m_Scene.spotLights;
        s.areaLights = m_Scene.areaLights;
        s.cameras = m_Scene.cameras;
        s.activeCameraIndex = m_Scene.activeCameraIndex;
        s.selectedIndex = m_Scene.selectedIndex;
        s.selectedKind = m_Scene.selectedKind;
        s.sunLight = sunLight;
        s.nextId = m_Scene.nextId;
        return s;
    }

    void ApplySnapshot(const SceneSnapshot& s) {
        m_Scene.objects = s.objects;
        m_Scene.pointLights = s.pointLights;
        m_Scene.spotLights = s.spotLights;
        m_Scene.areaLights = s.areaLights;
        m_Scene.cameras = s.cameras;
        m_Scene.activeCameraIndex = s.activeCameraIndex;
        m_Scene.selectedIndex = s.selectedIndex;
        m_Scene.selectedKind = s.selectedKind;
        sunLight = s.sunLight;
        m_Scene.nextId = s.nextId;
        m_MultiSelected.clear();
        for (auto& o : m_Scene.objects) o.physics.bodyId = UINT32_MAX;
    }

    void PushUndoSnapshot(const SceneSnapshot& snap) {
        if (m_Scene.playState != PlayState::Stopped) return;
        m_UndoStack.push_back(snap);
        if (m_UndoStack.size() > MAX_UNDO) m_UndoStack.erase(m_UndoStack.begin());
        m_RedoStack.clear();
    }

    void PushUndo() {
        if (m_Scene.playState != PlayState::Stopped) return;
        PushUndoSnapshot(CaptureSnapshot());
    }

    void Undo() {
        if (m_Scene.playState != PlayState::Stopped) { FROS_LOG_WARN("Undo disabled during Play mode."); return; }
        if (m_UndoStack.empty()) { FROS_LOG_INFO("Nothing to undo."); return; }
        m_RedoStack.push_back(CaptureSnapshot());
        SceneSnapshot s = m_UndoStack.back();
        m_UndoStack.pop_back();
        ApplySnapshot(s);
        FROS_LOG_INFO("Undo  (undo=%zu, redo=%zu)", m_UndoStack.size(), m_RedoStack.size());
    }

    void Redo() {
        if (m_Scene.playState != PlayState::Stopped) { FROS_LOG_WARN("Redo disabled during Play mode."); return; }
        if (m_RedoStack.empty()) { FROS_LOG_INFO("Nothing to redo."); return; }
        m_UndoStack.push_back(CaptureSnapshot());
        SceneSnapshot s = m_RedoStack.back();
        m_RedoStack.pop_back();
        ApplySnapshot(s);
        FROS_LOG_INFO("Redo  (undo=%zu, redo=%zu)", m_UndoStack.size(), m_RedoStack.size());
    }

    void CopySelected() {
        if (m_Scene.selectedKind != SelectionKind::Object ||
            m_Scene.selectedIndex < 0 ||
            m_Scene.selectedIndex >= (int)m_Scene.objects.size()) {
            FROS_LOG_WARN("Copy: no object selected.");
            return;
        }
        m_Clipboard = m_Scene.objects[m_Scene.selectedIndex];
        m_Clipboard.physics.bodyId = UINT32_MAX;
        m_HasClipboard = true;
        FROS_LOG_INFO("Copied: %s", m_Clipboard.name.c_str());
    }

    void Paste() {
        if (!m_HasClipboard) { FROS_LOG_WARN("Paste: clipboard empty."); return; }
        PushUndo();
        SceneObject obj = m_Clipboard;
        obj.id = m_Scene.nextId++;
        obj.name = m_Clipboard.name + " Copy";
        obj.model[3].x += 0.5f;
        obj.physics.bodyId = UINT32_MAX;
        m_Scene.objects.push_back(obj);
        m_Scene.selectedKind = SelectionKind::Object;
        m_Scene.selectedIndex = (int)m_Scene.objects.size() - 1;
        FROS_LOG_INFO("Pasted: %s", obj.name.c_str());
    }

    void Duplicate() {
        CopySelected();
        Paste();
    }

    void TrackItemForUndo() {
        if (m_Scene.playState != PlayState::Stopped) return;
        if (ImGui::IsItemActivated()) m_PendingInspector = CaptureSnapshot();
        if (ImGui::IsItemDeactivatedAfterEdit()) PushUndoSnapshot(m_PendingInspector);
    }

    void AddPrimitive(PrimitiveType type, const char* name) {
        PushUndo();
        glm::vec3 mn, mx;
        GetLocalAABB(type, mn, mx);
        float offsetY = -mn.y;
        auto model = glm::translate(glm::mat4(1.0f), glm::vec3(0, offsetY, 0));
        int idx = m_Scene.AddObject(name, type, model);
        m_Scene.objects[idx].physics.useGravity = (type != PrimitiveType::Floor && type != PrimitiveType::Plane);
        m_Scene.selectedKind = SelectionKind::Object;
        m_Scene.selectedIndex = idx;
        FROS_LOG_INFO("Added %s (y=%.2f).", name, offsetY);
    }

    static bool WorldToScreen(const glm::vec3& world, const glm::mat4& view, const glm::mat4& proj,
        const ImVec2& vpPos, const ImVec2& vpSize, ImVec2& out) {
        glm::vec4 clip = proj * view * glm::vec4(world, 1.0f);
        if (clip.w <= 0.01f) return false;
        glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (ndc.z < 0.0f || ndc.z > 1.0f) return false;
        out.x = vpPos.x + (ndc.x * 0.5f + 0.5f) * vpSize.x;
        out.y = vpPos.y + (0.5f - ndc.y * 0.5f) * vpSize.y;
        return true;
    }

    static bool DoPicking(const Scene& scene, const glm::mat4& view, const glm::mat4& proj,
        const ImVec2& vpPos, const ImVec2& vpSize, const ImVec2& mousePos,
        int& outIndex, bool includeFloor = true) {

        float ndcX = ((mousePos.x - vpPos.x) / vpSize.x) * 2.0f - 1.0f;
        float ndcY = 1.0f - ((mousePos.y - vpPos.y) / vpSize.y) * 2.0f;

        glm::vec3 camPos = glm::vec3(glm::inverse(view)[3]);
        glm::mat4 invVP = glm::inverse(proj * view);

        glm::vec4 farP = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);
        if (glm::abs(farP.w) < 1e-6f) return false;

        farP /= farP.w;

        glm::vec3 rayO = camPos;
        glm::vec3 rayD = glm::normalize(glm::vec3(farP) - camPos);

        int bestIdx = -1;
        float bestT = 1e9f;

        for (int i = 0; i < (int)scene.objects.size(); ++i) {
            const auto& obj = scene.objects[i];

            if (!includeFloor && obj.type == PrimitiveType::Floor)
                continue;

            glm::mat4 invM = glm::inverse(obj.model);

            glm::vec3 lo = glm::vec3(invM * glm::vec4(rayO, 1.0f));
            glm::vec3 ld = glm::vec3(invM * glm::vec4(rayD, 0.0f));

            glm::vec3 mn, mx;
            GetLocalAABB(obj.type, mn, mx);

            float tHit;

            if (RayAABB(lo, ld, mn, mx, tHit) && tHit < bestT) {
                bestT = tHit;
                bestIdx = i;
            }
        }

        outIndex = bestIdx;
        return bestIdx >= 0;
    }

    static void DrawOutline(ImDrawList* dl, const ImVec2& vpPos, const ImVec2& vpSize,
        const glm::mat4& view, const glm::mat4& proj, const SceneObject& obj) {
        glm::vec3 mn, mx; GetLocalAABB(obj.type, mn, mx);
        glm::vec3 c[8] = { { mn.x,mn.y,mn.z },{ mx.x,mn.y,mn.z },{ mn.x,mx.y,mn.z },{ mx.x,mx.y,mn.z },
                           { mn.x,mn.y,mx.z },{ mx.x,mn.y,mx.z },{ mn.x,mx.y,mx.z },{ mx.x,mx.y,mx.z } };
        ImVec2 s[8]; bool v[8] = {};
        for (int i = 0; i < 8; ++i)
            v[i] = WorldToScreen(glm::vec3(obj.model * glm::vec4(c[i], 1.0f)), view, proj, vpPos, vpSize, s[i]);
        static const int e[12][2] = { { 0,1 },{ 2,3 },{ 4,5 },{ 6,7 },{ 0,2 },{ 1,3 },{ 4,6 },{ 5,7 },{ 0,4 },{ 1,5 },{ 2,6 },{ 3,7 } };
        for (auto& ed : e) if (v[ed[0]] && v[ed[1]]) dl->AddLine(s[ed[0]], s[ed[1]], IM_COL32(63, 140, 135, 110), 5.0f);
        for (auto& ed : e) if (v[ed[0]] && v[ed[1]]) dl->AddLine(s[ed[0]], s[ed[1]], IM_COL32(80, 230, 215, 255), 1.5f);
    }

    static void ApplyDockLayout(ImGuiID dockspace_id, ImVec2 dockspace_size, int preset, ImVec2 viewport_size) {
        ImGui::DockBuilderRemoveNode(dockspace_id);
        ImGui::DockBuilderAddNode(dockspace_id, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspace_id, dockspace_size);
        ImGuiID dock_main = dockspace_id;

        if (preset == 0) {
            const float divider = ImGui::GetStyle().DockingSeparatorSize;

            const float targetViewportWidth = viewport_size.x - 640.0f;
            const float targetViewportHeight = viewport_size.y - 360.0f;

            const float tabBarHeight = ImGui::GetFrameHeight();

            float sidePanelWidth =
                (dockspace_size.x - targetViewportWidth - divider * 2.0f) * 0.5f;

            float bottomPanelHeight =
                dockspace_size.y - targetViewportHeight - tabBarHeight - divider - 21.0f;

            if (sidePanelWidth < 0.0f) sidePanelWidth = 0.0f;
            if (bottomPanelHeight < 0.0f) bottomPanelHeight = 0.0f;

            float bottomRatio =
                bottomPanelHeight / (dockspace_size.y - divider);

            ImGuiID dock_bottom = ImGui::DockBuilderSplitNode(
                dock_main, ImGuiDir_Down, bottomRatio, nullptr, &dock_main
            );

            ImGuiID dock_bl = ImGui::DockBuilderSplitNode(
                dock_bottom, ImGuiDir_Left, 0.50f, nullptr, &dock_bottom
            );

            float leftRatio =
                sidePanelWidth / (dockspace_size.x - divider);

            ImGuiID dock_left = ImGui::DockBuilderSplitNode(
                dock_main, ImGuiDir_Left, leftRatio, nullptr, &dock_main
            );

            float rightAvailableWidth =
                dockspace_size.x - sidePanelWidth - divider * 2.0f;

            float rightRatio = sidePanelWidth / rightAvailableWidth;

            ImGuiID dock_right = ImGui::DockBuilderSplitNode(
                dock_main, ImGuiDir_Right, rightRatio, nullptr, &dock_main
            );

            ImGui::DockBuilderDockWindow("Hierarchy", dock_left);
            ImGui::DockBuilderDockWindow("Inspector", dock_right);
            ImGui::DockBuilderDockWindow("Environment", dock_right);
            ImGui::DockBuilderDockWindow("Render", dock_right);
            ImGui::DockBuilderDockWindow("Viewport", dock_main);
            ImGui::DockBuilderDockWindow("Game", dock_main);
            ImGui::DockBuilderDockWindow("Assets", dock_bl);
            ImGui::DockBuilderDockWindow("Console", dock_bottom);
        }
        else if (preset == 1) {
            ImGuiID dock_bottom = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Down, 0.30f, nullptr, &dock_main);
            ImGuiID dock_bl = ImGui::DockBuilderSplitNode(dock_bottom, ImGuiDir_Left, 0.50f, nullptr, &dock_bottom);
            ImGuiID dock_left = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Left, 0.25f, nullptr, &dock_main);
            ImGuiID dock_right = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Right, 0.20f, nullptr, &dock_main);
            ImGui::DockBuilderDockWindow("Inspector", dock_left);
            ImGui::DockBuilderDockWindow("Environment", dock_left);
            ImGui::DockBuilderDockWindow("Render", dock_left);
            ImGui::DockBuilderDockWindow("Hierarchy", dock_right);
            ImGui::DockBuilderDockWindow("Viewport", dock_main);
            ImGui::DockBuilderDockWindow("Game", dock_main);
            ImGui::DockBuilderDockWindow("Assets", dock_bl);
            ImGui::DockBuilderDockWindow("Console", dock_bottom);
        }
        else if (preset == 2) {
            ImGuiID dock_bottom = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Down, 0.30f, nullptr, &dock_main);
            ImGuiID dock_bl = ImGui::DockBuilderSplitNode(dock_bottom, ImGuiDir_Left, 0.62f, nullptr, &dock_bottom);
            ImGuiID dock_left = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Left, 0.20f, nullptr, &dock_main);
            ImGuiID dock_right = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Right, 0.22f, nullptr, &dock_main);
            ImGui::DockBuilderDockWindow("Hierarchy", dock_left);
            ImGui::DockBuilderDockWindow("Inspector", dock_right);
            ImGui::DockBuilderDockWindow("Environment", dock_right);
            ImGui::DockBuilderDockWindow("Render", dock_right);
            ImGui::DockBuilderDockWindow("Viewport", dock_main);
            ImGui::DockBuilderDockWindow("Game", dock_main);
            ImGui::DockBuilderDockWindow("Assets", dock_bl);
            ImGui::DockBuilderDockWindow("Console", dock_bottom);
        }
        else if (preset == 3) {
            ImGuiID dock_bottom = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Down, 0.28f, nullptr, &dock_main);
            ImGuiID dock_bl = ImGui::DockBuilderSplitNode(dock_bottom, ImGuiDir_Left, 0.50f, nullptr, &dock_bottom);
            ImGuiID dock_left = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Left, 0.18f, nullptr, &dock_main);
            ImGuiID dock_right = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Right, 0.28f, nullptr, &dock_main);
            ImGui::DockBuilderDockWindow("Hierarchy", dock_left);
            ImGui::DockBuilderDockWindow("Inspector", dock_right);
            ImGui::DockBuilderDockWindow("Environment", dock_right);
            ImGui::DockBuilderDockWindow("Render", dock_right);
            ImGui::DockBuilderDockWindow("Viewport", dock_main);
            ImGui::DockBuilderDockWindow("Game", dock_main);
            ImGui::DockBuilderDockWindow("Assets", dock_bl);
            ImGui::DockBuilderDockWindow("Console", dock_bottom);
        }
        else {
            ImGuiID dock_bottom = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Down, 0.28f, nullptr, &dock_main);
            ImGuiID dock_bl = ImGui::DockBuilderSplitNode(dock_bottom, ImGuiDir_Left, 0.50f, nullptr, &dock_bottom);
            ImGuiID dock_right = ImGui::DockBuilderSplitNode(dock_main, ImGuiDir_Right, 0.28f, nullptr, &dock_main);
            ImGuiID dock_rt = ImGui::DockBuilderSplitNode(dock_right, ImGuiDir_Up, 0.50f, nullptr, &dock_right);
            ImGui::DockBuilderDockWindow("Hierarchy", dock_rt);
            ImGui::DockBuilderDockWindow("Inspector", dock_right);
            ImGui::DockBuilderDockWindow("Environment", dock_right);
            ImGui::DockBuilderDockWindow("Render", dock_right);
            ImGui::DockBuilderDockWindow("Viewport", dock_main);
            ImGui::DockBuilderDockWindow("Game", dock_main);
            ImGui::DockBuilderDockWindow("Assets", dock_bl);
            ImGui::DockBuilderDockWindow("Console", dock_bottom);
        }

        ImGui::DockBuilderFinish(dockspace_id);
        FROS_LOG_INFO("Dock layout applied (preset %d).", preset);
    }

    void RegisterEditorCommands() {
        ConsolePanel::RegisterCommand("stats", "Print scene info", [this](const ConsolePanel::Args&, ConsolePanel&) {
            FROS_LOG_INFO("Viewport: %dx%d | Objects: %zu | Point:%zu Spot:%zu Area:%zu | Cams:%zu Active:%d",
                viewportWidth, viewportHeight, m_Scene.objects.size(), m_Scene.pointLights.size(),
                m_Scene.spotLights.size(), m_Scene.areaLights.size(), m_Scene.cameras.size(), m_Scene.activeCameraIndex);
            });
        ConsolePanel::RegisterCommand("save", "Save scene [file]", [this](const ConsolePanel::Args& args, ConsolePanel&) {
            SceneIO::Save(m_Scene, sunLight, args.empty() ? "scene.fros" : args[0]);
            });
        ConsolePanel::RegisterCommand("load", "Load scene [file]", [this](const ConsolePanel::Args& args, ConsolePanel&) {
            SceneIO::Load(m_Scene, sunLight, args.empty() ? "scene.fros" : args[0]);
            });

        // Attach C# script to selected object
        ConsolePanel::RegisterCommand(
            "script_add",
            "Attach C# script to selected object [ClassName]",
            [this](const ConsolePanel::Args& args, ConsolePanel&) {

                if (m_Scene.selectedKind != SelectionKind::Object ||
                    m_Scene.selectedIndex < 0 ||
                    m_Scene.selectedIndex >= (int)m_Scene.objects.size()) {
                    FROS_LOG_WARN("script_add: select an object first.");
                    return;
                }

                auto& object = m_Scene.objects[m_Scene.selectedIndex];

                EntityID id = m_Scene.GetObjectEntityID(object.id);
                entt::entity entity = m_Scene.FindEntity(id);

                if (id == 0 || entity == entt::null) {
                    FROS_LOG_ERR("script_add: ECS entity not found.");
                    return;
                }

                ScriptComponent script;
                script.className = args.empty()
                    ? "FroSE.ScriptCore.MoveScript"
                    : args[0];

                m_Scene.GetRegistry().emplace_or_replace<ScriptComponent>(
                    entity, script
                );

                FROS_LOG_INFO(
                    "C# Script '%s' attached to '%s'.",
                    script.className.c_str(),
                    object.name.c_str()
                );
            }
        );

        ConsolePanel::RegisterCommand(
            "script_remove",
            "Remove C# script from selected object",
            [this](const ConsolePanel::Args&, ConsolePanel&) {

                if (m_Scene.selectedKind != SelectionKind::Object ||
                    m_Scene.selectedIndex < 0 ||
                    m_Scene.selectedIndex >= (int)m_Scene.objects.size()) {
                    FROS_LOG_WARN("script_remove: select an object first.");
                    return;
                }

                auto& object = m_Scene.objects[m_Scene.selectedIndex];

                EntityID id = m_Scene.GetObjectEntityID(object.id);
                entt::entity entity = m_Scene.FindEntity(id);

                if (id == 0 || entity == entt::null) {
                    FROS_LOG_ERR("script_remove: ECS entity not found.");
                    return;
                }

                auto& registry = m_Scene.GetRegistry();

                if (registry.remove<ScriptComponent>(entity) > 0) {
                    FROS_LOG_INFO(
                        "C# Script removed from '%s'.",
                        object.name.c_str()
                    );
                }
                else {
                    FROS_LOG_WARN("This object has no C# Script.");
                }
            }
        );

        ConsolePanel::RegisterCommand("reset", "Reset selected", [this](const ConsolePanel::Args&, ConsolePanel&) {
            if (m_Scene.selectedKind == SelectionKind::Object && m_Scene.selectedIndex >= 0 &&
                m_Scene.selectedIndex < (int)m_Scene.objects.size())
                m_Scene.objects[m_Scene.selectedIndex].model = glm::translate(glm::mat4(1.0f), glm::vec3(0, 1, 0));
            else if (m_Scene.selectedKind == SelectionKind::PointLight && m_Scene.selectedIndex >= 0 &&
                m_Scene.selectedIndex < (int)m_Scene.pointLights.size())
                m_Scene.pointLights[m_Scene.selectedIndex].position = glm::vec3(2.5f, 3.5f, 2.5f);
            else if (m_Scene.selectedKind == SelectionKind::SpotLight && m_Scene.selectedIndex >= 0 &&
                m_Scene.selectedIndex < (int)m_Scene.spotLights.size())
                m_Scene.spotLights[m_Scene.selectedIndex].position = glm::vec3(0.0f, 6.0f, 2.0f);
            else if (m_Scene.selectedKind == SelectionKind::AreaLight && m_Scene.selectedIndex >= 0 &&
                m_Scene.selectedIndex < (int)m_Scene.areaLights.size())
                m_Scene.areaLights[m_Scene.selectedIndex].position = glm::vec3(0.0f, 5.0f, 0.0f);
            else if (m_Scene.selectedKind == SelectionKind::Camera && m_Scene.selectedIndex >= 0 &&
                m_Scene.selectedIndex < (int)m_Scene.cameras.size())
                m_Scene.cameras[m_Scene.selectedIndex].position = glm::vec3(6.0f, 4.0f, 8.0f);
            });
        ConsolePanel::RegisterCommand("pos", "Usage: pos x y z", [this](const ConsolePanel::Args& args, ConsolePanel&) {
            if (args.size() < 3) { FROS_LOG_WARN("Usage: pos x y z"); return; }
            float x = std::stof(args[0]), y = std::stof(args[1]), z = std::stof(args[2]);
            if (m_Scene.selectedKind == SelectionKind::Object && m_Scene.selectedIndex >= 0 &&
                m_Scene.selectedIndex < (int)m_Scene.objects.size())
                m_Scene.objects[m_Scene.selectedIndex].model[3] = glm::vec4(x, y, z, 1.0f);
            else if (m_Scene.selectedKind == SelectionKind::PointLight && m_Scene.selectedIndex >= 0 &&
                m_Scene.selectedIndex < (int)m_Scene.pointLights.size())
                m_Scene.pointLights[m_Scene.selectedIndex].position = glm::vec3(x, y, z);
            else if (m_Scene.selectedKind == SelectionKind::SpotLight && m_Scene.selectedIndex >= 0 &&
                m_Scene.selectedIndex < (int)m_Scene.spotLights.size())
                m_Scene.spotLights[m_Scene.selectedIndex].position = glm::vec3(x, y, z);
            else if (m_Scene.selectedKind == SelectionKind::AreaLight && m_Scene.selectedIndex >= 0 &&
                m_Scene.selectedIndex < (int)m_Scene.areaLights.size())
                m_Scene.areaLights[m_Scene.selectedIndex].position = glm::vec3(x, y, z);
            else if (m_Scene.selectedKind == SelectionKind::Camera && m_Scene.selectedIndex >= 0 &&
                m_Scene.selectedIndex < (int)m_Scene.cameras.size())
                m_Scene.cameras[m_Scene.selectedIndex].position = glm::vec3(x, y, z);
            });
        ConsolePanel::RegisterCommand("tex", "Apply texture to selected: tex <file>", [this](const ConsolePanel::Args& args, ConsolePanel&) {
            if (args.empty()) { FROS_LOG_WARN("Usage: tex <file>"); return; }
            if (m_Scene.selectedKind != SelectionKind::Object || m_Scene.selectedIndex < 0) {
                FROS_LOG_WARN("tex: no object selected.");
                return;
            }
            m_Scene.objects[m_Scene.selectedIndex].albedoPath = args[0];
            FROS_LOG_INFO("Texture '%s' applied to '%s'.",
                args[0].c_str(), m_Scene.objects[m_Scene.selectedIndex].name.c_str());
            });

        ConsolePanel::RegisterCommand("reset_state", "Reset editor state (selection, gizmo, lock)", [this](const ConsolePanel::Args&, ConsolePanel&) {
            m_Scene.selectedKind = SelectionKind::None;
            m_Scene.selectedIndex = -1;
            m_MultiSelected.clear();
            m_LockSelection = false;
            m_gizmoDragActive = false;
            m_gizmoHoverActive = false;
            m_GizmoWasUsing = false;
            FROS_LOG_INFO("Editor state reset (selection/gizmo/lock).");
            });

        ConsolePanel::RegisterCommand("state", "Dump editor state for debug", [this](const ConsolePanel::Args&, ConsolePanel&) {
            FROS_LOG_INFO("=== STATE DUMP ===");
            FROS_LOG_INFO("objects=%zu pointLights=%zu spotLights=%zu areaLights=%zu cameras=%zu activeCam=%d",
                m_Scene.objects.size(), m_Scene.pointLights.size(), m_Scene.spotLights.size(),
                m_Scene.areaLights.size(), m_Scene.cameras.size(), m_Scene.activeCameraIndex);
            FROS_LOG_INFO("selectedKind=%d selectedIndex=%d multiSelected=%zu playState=%d",
                (int)m_Scene.selectedKind, m_Scene.selectedIndex, m_MultiSelected.size(), (int)m_Scene.playState);
            FROS_LOG_INFO("viewport=%dx%d game=%dx%d cameraSpeed=%.2f",
                viewportWidth, viewportHeight, gameWidth, gameHeight, cameraSpeed);
            FROS_LOG_INFO("gizmoDragActive=%d gizmoHoverActive=%d gizmoWasUsing=%d",
                (int)m_gizmoDragActive, (int)m_gizmoHoverActive, (int)m_GizmoWasUsing);
            FROS_LOG_INFO("lockSelection=%d textInputActive=%d",
                (int)m_LockSelection, (int)IsTextInputActive());
            FROS_LOG_INFO("raw ImGuizmo::IsUsing=%d raw ImGuizmo::IsOver=%d",
                (int)ImGuizmo::IsUsing(), (int)ImGuizmo::IsOver());
            FROS_LOG_INFO("undoStack=%zu redoStack=%zu", m_UndoStack.size(), m_RedoStack.size());
            if (m_pCamera)
                FROS_LOG_INFO("cam pos=(%.2f,%.2f,%.2f) yaw=%.1f pitch=%.1f speed=%.2f",
                    m_pCamera->Position.x, m_pCamera->Position.y, m_pCamera->Position.z,
                    m_pCamera->Yaw, m_pCamera->Pitch, m_pCamera->Speed);
            });
    }
};