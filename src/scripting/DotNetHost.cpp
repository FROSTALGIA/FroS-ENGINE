#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "scripting/DotNetHost.h"
#include "core/Logger.h"
#include "core/Scene.h"

#include <nethost.h>
#include <hostfxr.h>
#include <coreclr_delegates.h>

#include <array>
#include <cmath>
#include <string>
#include <filesystem>
#include <unordered_set>

// ------------------------------------------------------------
// Native callbacks: C# -> C++ -> ECS
// ------------------------------------------------------------

static int __cdecl NativeGetPosition(
    void* sceneHandle,
    std::uint64_t entityID,
    float* x,
    float* y,
    float* z)
{
    if (!sceneHandle || !x || !y || !z)
        return 0;

    auto* scene = static_cast<Scene*>(sceneHandle);

    entt::entity entity = scene->FindEntity(entityID);

    if (entity == entt::null)
        return 0;

    auto& registry = scene->GetRegistry();

    auto* transform = registry.try_get<TransformComponent>(entity);

    if (!transform)
        return 0;

    *x = transform->position.x;
    *y = transform->position.y;
    *z = transform->position.z;

    return 1;
}

static int __cdecl NativeSetPosition(
    void* sceneHandle,
    std::uint64_t entityID,
    float x,
    float y,
    float z)
{
    if (!sceneHandle)
        return 0;

    auto* scene = static_cast<Scene*>(sceneHandle);

    entt::entity entity = scene->FindEntity(entityID);

    if (entity == entt::null)
        return 0;

    auto& registry = scene->GetRegistry();

    auto* transform = registry.try_get<TransformComponent>(entity);

    if (!transform)
        return 0;

    transform->position = glm::vec3(x, y, z);
    transform->dirty = true;

    return 1;
}

// ------------------------------------------------------------
// Destructor
// ------------------------------------------------------------

DotNetHost::~DotNetHost() {
    Shutdown();
}

// ------------------------------------------------------------
// Initialize
// ------------------------------------------------------------

bool DotNetHost::Initialize() {
    if (m_Initialized)
        return true;

    const std::filesystem::path managedDir =
        std::filesystem::path(FROS_SOURCE_DIR)
        / "Scripting"
        / "FroSE.ScriptCore"
        / "bin"
        / FROS_BUILD_CONFIG
        / "net10.0";

    const auto assemblyPath = managedDir / "FroSE.ScriptCore.dll";
    const auto configPath = managedDir / "FroSE.ScriptCore.runtimeconfig.json";

    if (!std::filesystem::exists(assemblyPath) ||
        !std::filesystem::exists(configPath)) {
        FROS_LOG_ERR("DotNetHost: C# assembly or runtimeconfig not found.");
        return false;
    }

    // Find hostfxr

    std::array<char_t, 4096> hostfxrPath{};
    size_t hostfxrPathSize = hostfxrPath.size();

    int rc = get_hostfxr_path(
        hostfxrPath.data(),
        &hostfxrPathSize,
        nullptr
    );

    if (rc != 0) {
        FROS_LOG_ERR("DotNetHost: get_hostfxr_path failed: %d", rc);
        return false;
    }

    // Load hostfxr.dll

    HMODULE hostfxr = LoadLibraryW(hostfxrPath.data());

    if (!hostfxr) {
        FROS_LOG_ERR(
            "DotNetHost: cannot load hostfxr.dll. Error: %lu",
            GetLastError()
        );
        return false;
    }

    m_HostFxrLibrary = hostfxr;

    auto initFn =
        reinterpret_cast<hostfxr_initialize_for_runtime_config_fn>(
            GetProcAddress(hostfxr, "hostfxr_initialize_for_runtime_config")
        );

    auto getDelegateFn =
        reinterpret_cast<hostfxr_get_runtime_delegate_fn>(
            GetProcAddress(hostfxr, "hostfxr_get_runtime_delegate")
        );

    auto closeFn =
        reinterpret_cast<hostfxr_close_fn>(
            GetProcAddress(hostfxr, "hostfxr_close")
        );

    if (!initFn || !getDelegateFn || !closeFn) {
        FROS_LOG_ERR("DotNetHost: required hostfxr exports are missing.");
        return false;
    }

    // Initialize .NET

    const std::wstring configPathW = configPath.wstring();

    hostfxr_handle context = nullptr;

    rc = initFn(
        configPathW.c_str(),
        nullptr,
        &context
    );

    if (rc < 0 || !context) {
        FROS_LOG_ERR(
            "DotNetHost: hostfxr initialization failed: 0x%08X",
            rc
        );

        if (context)
            closeFn(context);

        return false;
    }

    if (rc == 2) {
        FROS_LOG_WARN(
            "DotNetHost: runtime properties differ from existing host."
        );
    }

    // Get assembly loading delegate

    load_assembly_and_get_function_pointer_fn loadAssembly = nullptr;

    rc = getDelegateFn(
        context,
        hdt_load_assembly_and_get_function_pointer,
        reinterpret_cast<void**>(&loadAssembly)
    );

    closeFn(context);

    if (rc != 0 || !loadAssembly) {
        FROS_LOG_ERR(
            "DotNetHost: cannot get assembly loading delegate: 0x%08X",
            rc
        );
        return false;
    }

    // Load C# methods

    const std::wstring assemblyPathW = assemblyPath.wstring();

    const wchar_t* typeName =
        L"FroSE.ScriptCore.NativeExports, FroSE.ScriptCore";

    auto loadMethod = [&](const wchar_t* methodName, void** result) {
        int resultCode = loadAssembly(
            assemblyPathW.c_str(),
            typeName,
            methodName,
            UNMANAGEDCALLERSONLY_METHOD,
            nullptr,
            result
        );

        if (resultCode != 0 || !*result) {
            FROS_LOG_ERR(
                "DotNetHost: cannot load C# method. Error: 0x%08X",
                resultCode
            );
            return false;
        }

        return true;
    };

    if (!loadMethod(
        L"Initialize",
        reinterpret_cast<void**>(&m_Initialize)))
        return false;

    if (!loadMethod(
        L"Update",
        reinterpret_cast<void**>(&m_Update)))
        return false;

    if (!loadMethod(
        L"ConfigureNativeApi",
        reinterpret_cast<void**>(&m_ConfigureNativeApi)))
        return false;

    if (!loadMethod(
        L"UpdateEntity",
        reinterpret_cast<void**>(&m_UpdateEntity)))
        return false;

    if (!loadMethod(
        L"DestroyScript",
        reinterpret_cast<void**>(&m_DestroyScript)))
        return false;

    if (!loadMethod(
        L"GetUpdateCount",
        reinterpret_cast<void**>(&m_GetUpdateCount)))
        return false;

    if (!loadMethod(
        L"GetLastDeltaTime",
        reinterpret_cast<void**>(&m_GetLastDeltaTime)))
        return false;

    if (!loadMethod(
        L"Shutdown",
        reinterpret_cast<void**>(&m_Shutdown)))
        return false;

    // Initialize C# ScriptCore

    if (m_Initialize() != 1) {
        FROS_LOG_ERR("DotNetHost: C# Initialize returned failure.");
        return false;
    }

    // Give C# access to ECS callbacks

    int nativeApiResult = m_ConfigureNativeApi(
        reinterpret_cast<void*>(NativeGetPosition),
        reinterpret_cast<void*>(NativeSetPosition)
    );

    if (nativeApiResult != 1) {
        FROS_LOG_ERR("DotNetHost: ConfigureNativeApi failed.");
        m_Shutdown();
        return false;
    }

    m_Initialized = true;

    FROS_LOG_INFO("DotNetHost: .NET 10 initialized successfully.");
    FROS_LOG_INFO("DotNetHost: FroSE.ScriptCore loaded.");
    FROS_LOG_INFO("DotNetHost: ECS Native API connected.");

    return true;
}

// ------------------------------------------------------------
// Stop all running scripts
// ------------------------------------------------------------

void DotNetHost::StopScripts() {
    if (m_DestroyScript) {
        for (std::uint64_t id : m_ActiveScripts) {
            m_DestroyScript(id);
        }
    }

    m_ActiveScripts.clear();
    m_WasPlaying = false;
}

// ------------------------------------------------------------
// Update scripts
// ------------------------------------------------------------

void DotNetHost::Update(Scene& scene, float deltaTime) {
    if (!m_Initialized)
        return;

    // Play остановлен: вызываем OnDestroy у всех скриптов.
    if (scene.playState == PlayState::Stopped) {
        if (m_WasPlaying || !m_ActiveScripts.empty())
            StopScripts();

        return;
    }

    // На паузе скрипты сохраняются, но не обновляются.
    if (scene.playState != PlayState::Playing)
        return;

    if (!std::isfinite(deltaTime) || deltaTime < 0.0f)
        return;

    m_WasPlaying = true;

    // Общий счётчик вызовов Update.
    if (m_Update)
        m_Update(deltaTime);

    std::unordered_set<std::uint64_t> currentScripts;

    for (auto& object : scene.objects) {
        const std::uint64_t entityID =
            scene.GetObjectEntityID(object.id);

        if (entityID == 0)
            continue;

        entt::entity entity = scene.FindEntity(entityID);

        if (entity == entt::null)
            continue;

        auto& registry = scene.GetRegistry();

        auto* script = registry.try_get<ScriptComponent>(entity);

        if (!script || !script->enabled)
            continue;

        // Передаём C# имя класса, EntityID и Scene.
        int result = m_UpdateEntity(
            entityID,
            script->className.c_str(),
            &scene,
            deltaTime
        );

        if (result != 0) {
            FROS_LOG_ERR(
                "C# Script '%s' failed on Entity %llu. Error: %d. Script disabled.",
                script->className.c_str(),
                static_cast<unsigned long long>(entityID),
                result
            );

            script->enabled = false;

            if (m_DestroyScript)
                m_DestroyScript(entityID);

            continue;
        }

        currentScripts.insert(entityID);
    }

    // Удаляем скрипты, которые больше не прикреплены к объектам.
    for (std::uint64_t oldID : m_ActiveScripts) {
        if (currentScripts.find(oldID) == currentScripts.end()) {
            if (m_DestroyScript)
                m_DestroyScript(oldID);
        }
    }

    m_ActiveScripts = std::move(currentScripts);
}

// ------------------------------------------------------------
// Statistics
// ------------------------------------------------------------

int32_t DotNetHost::GetUpdateCount() const {
    if (!m_Initialized || !m_GetUpdateCount)
        return 0;

    return m_GetUpdateCount();
}

float DotNetHost::GetLastDeltaTime() const {
    if (!m_Initialized || !m_GetLastDeltaTime)
        return 0.0f;

    return m_GetLastDeltaTime();
}

// ------------------------------------------------------------
// Shutdown
// ------------------------------------------------------------

void DotNetHost::Shutdown() {
    if (!m_Initialized)
        return;

    StopScripts();

    if (m_Shutdown)
        m_Shutdown();

    m_Initialized = false;

    FROS_LOG_INFO("DotNetHost: C# Runtime stopped.");
}