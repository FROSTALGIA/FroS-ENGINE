#include <iostream>
#include <memory>
#include <cstdio>
#include <crtdbg.h>

#define WIN32_LEAN_AND_MEAN

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

#include <Graphics/GraphicsEngineD3D11/interface/EngineFactoryD3D11.h>
#include <Graphics/GraphicsEngine/interface/RenderDevice.h>
#include <Graphics/GraphicsEngine/interface/DeviceContext.h>
#include <Graphics/GraphicsEngine/interface/SwapChain.h>
#include <Graphics/GraphicsEngine/interface/TextureView.h>
#include <Common/interface/RefCntAutoPtr.hpp>
#include <Imgui/interface/ImGuiImplDiligent.hpp>

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "ImGuizmo.h"

#include "core/Camera.h"
#include "core/Config.h"
#include "core/Logger.h"
#include "core/Splash.h"
#include "render/Renderer.h"
#include "editor/EditorUI.h"
#include "core/SoundSystem.h"
#include "core/PhysicsWorld.h"
#include "core/VFS.h"
#include "core/CrashHandler.h"
#include "scripting/DotNetHost.h"

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

using namespace Diligent;

static FILE* g_DbgFile = nullptr;

static void Mark(const char* msg) {
    if (!g_DbgFile) {
        wchar_t exePath[MAX_PATH] = {};

        DWORD len = GetModuleFileNameW(
            nullptr,
            exePath,
            MAX_PATH
        );

        if (len == 0 || len >= MAX_PATH)
            return;

        std::wstring dir(exePath);
        size_t pos = dir.find_last_of(L"\\/");

        if (pos != std::wstring::npos)
            dir = dir.substr(0, pos);

        std::wstring path = dir + L"\\debug_trace.txt";

        g_DbgFile = _wfopen(path.c_str(), L"w");

        if (g_DbgFile) {
            fprintf(g_DbgFile, "=== FroS debug trace ===\n");
            fflush(g_DbgFile);
        }
    }

    if (g_DbgFile) {
        fprintf(g_DbgFile, "%s\n", msg);
        fflush(g_DbgFile);
    }
}

static GLFWwindow* g_Window = nullptr;
static RefCntAutoPtr<IRenderDevice>  g_pDevice;
static RefCntAutoPtr<IDeviceContext> g_pImmediateContext;
static RefCntAutoPtr<ISwapChain>     g_pSwapChain;
static ImGuiImplDiligent* g_pImGui = nullptr;
static double g_ScrollY = 0.0;

static void ScrollCallback(GLFWwindow*, double, double yoffset) {
    g_ScrollY += yoffset;
}

int main() {
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_DEBUG);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_DEBUG);
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_DEBUG);

    FrosLogger::Get().BeginSession();

    Mark("main: start");
    CrashHandler::Install();
    Mark("crash handler installed");

    SplashScreen::Show(640, 300);
    SplashScreen::SetProgress(0.05f, L"Initializing GLFW...");
    Mark("splash shown");

    if (!glfwInit()) {
        FROS_LOG_CRITICAL("Failed to initialize GLFW.");
        SplashScreen::Close();
        return -1;
    }
    Mark("glfwInit ok");

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    g_Window = glfwCreateWindow(1600, 900, "FroS:ENGINE 0.1.1.1-beta", nullptr, nullptr);
    if (!g_Window) {
        FROS_LOG_CRITICAL("Failed to create GLFW window.");
        SplashScreen::Close();
        return -1;
    }
    Mark("glfw window created");

    glfwSetScrollCallback(g_Window, ScrollCallback);
    SplashScreen::SetProgress(0.15f, L"Creating render device...");

    auto* GetFactory = Diligent::LoadGraphicsEngineD3D11();
    if (!GetFactory) {
        FROS_LOG_CRITICAL("Failed to load Diligent D3D11 factory.");
        SplashScreen::Close();
        return -1;
    }
    auto* pFactory = GetFactory();
    if (!pFactory) {
        FROS_LOG_CRITICAL("D3D11 factory is null.");
        SplashScreen::Close();
        return -1;
    }
    Mark("diligent factory loaded");
    SplashScreen::SetProgress(0.25f, L"Initializing Direct3D 11...");

    EngineD3D11CreateInfo CI;
    CI.D3D11ValidationFlags = D3D11_VALIDATION_FLAG_NONE;
    CI.EnableValidation = false;
    pFactory->CreateDeviceAndContextsD3D11(CI, &g_pDevice, &g_pImmediateContext);
    if (!g_pDevice) {
        FROS_LOG_CRITICAL("Failed to create RenderDevice.");
        SplashScreen::Close();
        return -1;
    }
    Mark("d3d11 device created");
    SplashScreen::SetProgress(0.35f, L"Creating swap chain...");

    SwapChainDesc SCDesc;
    SCDesc.Width = 1600;
    SCDesc.Height = 900;
    SCDesc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB;
    SCDesc.DepthBufferFormat = TEX_FORMAT_D32_FLOAT;
    SCDesc.PreTransform = SURFACE_TRANSFORM_IDENTITY;

    NativeWindow W;
    W.hWnd = glfwGetWin32Window(g_Window);
    pFactory->CreateSwapChainD3D11(g_pDevice, g_pImmediateContext, SCDesc,
        FullScreenModeDesc{}, W, &g_pSwapChain);
    Mark("swapchain created");
    SplashScreen::SetProgress(0.45f, L"Initializing ImGui...");

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.IniFilename = "imgui.ini";

    ImGui_ImplGlfw_InitForOther(g_Window, true);
    ImGuiDiligentCreateInfo ImGuiCI(g_pDevice.RawPtr(), SCDesc);
    g_pImGui = new ImGuiImplDiligent(ImGuiCI);
    Mark("imgui initialized");
    SplashScreen::SetProgress(0.55f, L"Loading shaders & geometry...");

    {
        Mark("before VFS::Init");
        VFS::Get().Init();
        Mark("after VFS::Init");

        SoundSystem::Init();
        Mark("after SoundSystem::Init");
        PhysicsWorld::Get().Init();
        Mark("after PhysicsWorld::Init");

        Renderer cubeRenderer;
        cubeRenderer.Init(g_pDevice, g_pImmediateContext);
        Mark("after Renderer::Init");

        Camera camera;
        EditorUI editorUI;
        editorUI.Init(g_pDevice);
        editorUI.SetCamera(&camera);
        Mark("after EditorUI ctor/Init");

        if (auto* cv = CVarRegistry::Get().Find("snd_MasterVolume"))
            SoundSystem::SetMasterVolume(cv->fValue);
        Mark("after SetMasterVolume");

        SplashScreen::SetProgress(0.80f, L"Loading configuration...");
        EngineConfig::LoadStartupChain([&](const std::string& line) {
            editorUI.GetConsole().Execute(line);
            });
        Mark("after LoadStartupChain");

        DotNetHost dotNetHost;

        if (!dotNetHost.Initialize()) {
            FROS_LOG_ERR("C# Runtime unavailable. Scripting disabled.");
        }

        SplashScreen::SetProgress(0.95f, L"Starting Editor...");

        FROS_LOG_CRITICAL("Engine ready. Entering main loop.");
        ImGui::StyleColorsDark();
        EditorUI::ApplyFroSStyle();

        SplashScreen::SetProgress(1.0f, L"Starting Editor...");
        SplashScreen::EnsureVisibleFor(500);
        SplashScreen::Close();
        glfwShowWindow(g_Window);
        Mark("entering main loop");

        while (!glfwWindowShouldClose(g_Window)) {
            Mark("loop: begin");

            glfwPollEvents();
            if (glfwWindowShouldClose(g_Window)) break;

            SoundSystem::Update();
            Mark("loop: after SoundSystem::Update");

            // F11
            static bool isFullscreen = false;
            static bool f11Pressed = false;
            if (glfwGetKey(g_Window, GLFW_KEY_F11) == GLFW_PRESS && !f11Pressed) {
                f11Pressed = true;
                isFullscreen = !isFullscreen;
                if (isFullscreen) {
                    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
                    const GLFWvidmode* mode = glfwGetVideoMode(monitor);
                    int mx, my;
                    glfwGetMonitorPos(monitor, &mx, &my);
                    glfwSetWindowAttrib(g_Window, GLFW_DECORATED, GLFW_FALSE);
                    glfwSetWindowPos(g_Window, mx, my);
                    glfwSetWindowSize(g_Window, mode->width, mode->height);
                }
                else {
                    glfwSetWindowAttrib(g_Window, GLFW_DECORATED, GLFW_TRUE);
                    glfwSetWindowPos(g_Window, 100, 100);
                    glfwSetWindowSize(g_Window, 1600, 900);
                }
                FROS_LOG_INFO("Fullscreen toggled -> %s", isFullscreen ? "ON" : "OFF");
            }
            else if (glfwGetKey(g_Window, GLFW_KEY_F11) == GLFW_RELEASE) {
                f11Pressed = false;
            }

            // F4
            static bool f4Pressed = false;
            if (glfwGetKey(g_Window, GLFW_KEY_F4) == GLFW_PRESS && !f4Pressed) {
                f4Pressed = true;
                Scene& s = editorUI.GetScene();
                int n = (int)s.cameras.size();
                if (n == 0) {
                    FROS_LOG_WARN("F4: no cameras in scene.");
                }
                else {
                    if (s.activeCameraIndex == -1) s.activeCameraIndex = 0;
                    else if (s.activeCameraIndex + 1 < n) s.activeCameraIndex++;
                    else s.activeCameraIndex = -1;
                    if (s.activeCameraIndex == -1)
                        FROS_LOG_INFO("F4: view -> Editor");
                    else
                        FROS_LOG_INFO("F4: view -> %s",
                            s.cameras[s.activeCameraIndex].name.c_str());
                }
            }
            else if (glfwGetKey(g_Window, GLFW_KEY_F4) == GLFW_RELEASE) {
                f4Pressed = false;
            }

            int fbW, fbH;
            glfwGetFramebufferSize(g_Window, &fbW, &fbH);
            if (!glfwWindowShouldClose(g_Window) && fbW > 0 && fbH > 0 &&
                ((Uint32)fbW != SCDesc.Width || (Uint32)fbH != SCDesc.Height))
            {
                SCDesc.Width = (Uint32)fbW;
                SCDesc.Height = (Uint32)fbH;
                g_pSwapChain->Resize(SCDesc.Width, SCDesc.Height);
                FROS_LOG_VERBOSE("SwapChain resized -> %ux%u", SCDesc.Width, SCDesc.Height);
            }

            static float lastFrame = 0.0f;
            float currentFrame = (float)glfwGetTime();
            float deltaTime = currentFrame - lastFrame;
            if (lastFrame == 0.0f) deltaTime = 0.0f;
            lastFrame = currentFrame;

            bool isRightMouseDown =
                glfwGetMouseButton(g_Window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;

            bool textInputActive = editorUI.IsTextInputActive();

            Scene& scn = editorUI.GetScene();

            bool throughCamera =
                scn.activeCameraIndex >= 0 &&
                scn.activeCameraIndex < (int)scn.cameras.size();

            bool isGizmoUsing = editorUI.IsGizmoDragging();

            bool viewportHovered = editorUI.IsViewportHovered();

            // ----------------------------------------------------
            // Camera mouse capture
            // ----------------------------------------------------

            static bool wasRightMouseDown = false;
            static bool cameraMouseCaptured = false;

            bool rightMousePressed =
                isRightMouseDown && !wasRightMouseDown;

            // Захватываем мышь только если RMB НАЖАТ над Viewport.
            if (rightMousePressed) {
                cameraMouseCaptured =
                    viewportHovered &&
                    !textInputActive &&
                    !throughCamera &&
                    !isGizmoUsing &&
                    !editorUI.IsGizmoHovering();

                if (cameraMouseCaptured) {
                    int w, h;
                    glfwGetWindowSize(g_Window, &w, &h);

                    glfwSetCursorPos(
                        g_Window,
                        w / 2.0,
                        h / 2.0
                    );

                    camera.firstMouse = true;
                }
            }

            // Отпустили RMB — освобождаем камеру.
            if (!isRightMouseDown) {
                cameraMouseCaptured = false;
            }

            wasRightMouseDown = isRightMouseDown;

            // ----------------------------------------------------
            // Cursor mode
            // ----------------------------------------------------

            static bool cursorDisabled = false;

            if (cameraMouseCaptured && !cursorDisabled) {
                glfwSetInputMode(
                    g_Window,
                    GLFW_CURSOR,
                    GLFW_CURSOR_DISABLED
                );

                cursorDisabled = true;
            }
            else if (!cameraMouseCaptured && cursorDisabled) {
                glfwSetInputMode(
                    g_Window,
                    GLFW_CURSOR,
                    GLFW_CURSOR_NORMAL
                );

                cursorDisabled = false;
            }

            // ----------------------------------------------------
            // Camera update
            // ----------------------------------------------------

            float wheel = (float)g_ScrollY;
            g_ScrollY = 0.0;

            bool blockCamera =
                textInputActive ||
                isGizmoUsing ||
                throughCamera;

            // Камера работает только над Viewport
            // либо пока уже захвачена мышь.
            bool allowCameraInput =
                viewportHovered || cameraMouseCaptured;

            if (!blockCamera && allowCameraInput) {
                camera.Update(g_Window, deltaTime, false, wheel);
            }
            else {
                camera.Update(g_Window, deltaTime, true, 0.0f);
            }

            Mark("loop: after camera update");

            if (dotNetHost.IsInitialized()) {
                dotNetHost.Update(scn, deltaTime);
            }

            // ECS -> Scene -> Physics
            for (auto& obj : scn.objects) {

                if (!scn.SyncObjectFromECS(obj))
                    continue;

                // Если у объекта уже есть физическое тело,
                // передаём новый Transform в Jolt.
                if (obj.physics.bodyId != UINT32_MAX) {
                    PhysicsWorld::Get().SetBodyTransform(
                        obj.physics.bodyId,
                        obj.model
                    );
                }
            }

            // Physics update
            if (scn.playState == PlayState::Playing) {
                PhysicsWorld::Get().Step(scn, deltaTime);
            }

            ImGui_ImplGlfw_NewFrame();
            g_pImGui->NewFrame(SCDesc.Width, SCDesc.Height, SCDesc.PreTransform);
            ImGuizmo::BeginFrame();
            Mark("loop: imgui new frame ok");

            int vpW = editorUI.viewportWidth > 0 ? editorUI.viewportWidth : 1;
            int vpH = editorUI.viewportHeight > 0 ? editorUI.viewportHeight : 1;
            float aspect = (float)vpW / (float)vpH;

            glm::mat4 view = camera.GetViewMatrix();
            glm::mat4 proj = camera.GetProjectionMatrix(aspect);
            glm::vec3 renderCamPos = camera.Position;
            if (throughCamera) {
                const auto& c = scn.cameras[scn.activeCameraIndex];
                view = c.GetViewMatrix();
                proj = glm::perspectiveRH_ZO(glm::radians(c.fov), aspect, c.nearZ, c.farZ);
                renderCamPos = c.position;
            }

            {
                glm::vec3 listenerPos = renderCamPos;
                glm::vec3 listenerFwd = camera.Front;
                if (throughCamera) {
                    const auto& c = scn.cameras[scn.activeCameraIndex];
                    listenerFwd = c.GetForward();
                }
                SoundSystem::UpdateListener(listenerPos, listenerFwd, glm::vec3(0.0f, 1.0f, 0.0f));
            }

            editorUI.cameraSpeed = camera.Speed;

            cubeRenderer.EnsureViewportSize(g_pDevice, editorUI.viewportWidth, editorUI.viewportHeight);
            cubeRenderer.EnsureGameSize(g_pDevice, editorUI.gameWidth, editorUI.gameHeight);

            Mark("loop: before Renderer::Render");
            cubeRenderer.Render(g_pImmediateContext, editorUI.GetScene(), view, proj,
                editorUI.sunLight, renderCamPos,
                cubeRenderer.GetViewportRTV(), cubeRenderer.GetViewportDSV(),
                cubeRenderer.m_ViewportWidth, cubeRenderer.m_ViewportHeight,
                editorUI.GetRenderMode(), editorUI.GetShowGrid(), editorUI.GetShowColliders());

            if (editorUI.gameWidth > 0 && editorUI.gameHeight > 0) {
                float gameAspect = (float)editorUI.gameWidth / (float)editorUI.gameHeight;
                glm::mat4 gameView;
                glm::mat4 gameProj;
                glm::vec3 gameCamPos;
                if (scn.activeCameraIndex >= 0 && scn.activeCameraIndex < (int)scn.cameras.size()) {
                    const auto& c = scn.cameras[scn.activeCameraIndex];
                    gameView = c.GetViewMatrix();
                    gameProj = glm::perspectiveRH_ZO(glm::radians(c.fov), gameAspect, c.nearZ, c.farZ);
                    gameCamPos = c.position;
                }
                else {
                    gameView = camera.GetViewMatrix();
                    gameProj = camera.GetProjectionMatrix(gameAspect);
                    gameCamPos = camera.Position;
                }
                cubeRenderer.Render(g_pImmediateContext, scn, gameView, gameProj,
                    editorUI.sunLight, gameCamPos,
                    cubeRenderer.GetGameRTV(), cubeRenderer.GetGameDSV(),
                    editorUI.gameWidth, editorUI.gameHeight,
                    0, false, false);
            }
            Mark("loop: after Renderer::Render");

            ImTextureID texId = (ImTextureID)cubeRenderer.GetViewportSRV();
            ImTextureID gameTexId = (ImTextureID)cubeRenderer.GetGameSRV();

            Mark("loop: before EditorUI::Draw");
            editorUI.Draw(view, proj, texId, gameTexId, cameraMouseCaptured);
            Mark("loop: after EditorUI::Draw");

            if (editorUI.IsExitRequested()) {
                glfwSetWindowShouldClose(g_Window, GLFW_TRUE);
            }

            ImGui::Render();
            Mark("loop: after ImGui::Render");

            auto* pRTV = g_pSwapChain->GetCurrentBackBufferRTV();
            auto* pDSV = g_pSwapChain->GetDepthBufferDSV();
            g_pImmediateContext->SetRenderTargets(1, &pRTV, pDSV,
                RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            float clearColor[] = { 0.08f, 0.08f, 0.10f, 1.0f };
            g_pImmediateContext->ClearRenderTarget(pRTV, clearColor,
                RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            g_pImmediateContext->ClearDepthStencil(pDSV, CLEAR_DEPTH_FLAG, 1.0f, 0,
                RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            Mark("loop: before ImGui::Render(GPU)");
            g_pImGui->Render(g_pImmediateContext);
            Mark("loop: after ImGui::Render(GPU)");
            g_pSwapChain->Present(1);
            Mark("loop: after Present");
        } // конец while

        // C# Runtime статистика и остановка
        if (dotNetHost.IsInitialized()) {
            FROS_LOG_INFO(
                "C# Update calls: %d | Last delta: %.6f",
                dotNetHost.GetUpdateCount(),
                dotNetHost.GetLastDeltaTime()
            );

            dotNetHost.Shutdown();
        }

    } // конец внешнего блока

    SoundSystem::Shutdown();
    Mark("shutdown: SoundSystem");
    PhysicsWorld::Get().Shutdown();
    Mark("shutdown: PhysicsWorld");

    ImGui_ImplGlfw_Shutdown();
    ImGuiIO& shio = ImGui::GetIO();
    shio.BackendPlatformUserData = nullptr;
    shio.BackendRendererUserData = nullptr;

    VFS::Get().Shutdown();
    Mark("shutdown: VFS");

    delete g_pImGui;
    g_pImGui = nullptr;
    if (ImGui::GetCurrentContext() != nullptr) {
        ImGui::DestroyContext();
    }
    Mark("shutdown: ImGui");

    g_pSwapChain.Release();
    g_pImmediateContext.Release();
    g_pDevice.Release();
    Mark("shutdown: Diligent");

    glfwDestroyWindow(g_Window);
    glfwTerminate();
    Mark("main: exit 0");
    return 0;
}