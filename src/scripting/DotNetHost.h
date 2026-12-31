#pragma once

#include <cstdint>
#include <unordered_set>

class Scene;

class DotNetHost {
public:
    DotNetHost() = default;
    ~DotNetHost();

    bool Initialize();
    void Update(Scene& scene, float deltaTime);
    void Shutdown();

    bool IsInitialized() const {
        return m_Initialized;
    }

    int32_t GetUpdateCount() const;
    float GetLastDeltaTime() const;

private:
    using InitializeFn = int(__cdecl*)();
    using UpdateFn = void(__cdecl*)(float);

    using ConfigureNativeApiFn =
        int(__cdecl*)(void*, void*);

    using UpdateEntityFn =
        int(__cdecl*)(std::uint64_t, const char*, void*, float);

    using DestroyScriptFn =
        void(__cdecl*)(std::uint64_t);

    using GetUpdateCountFn = int32_t(__cdecl*)();
    using GetLastDeltaTimeFn = float(__cdecl*)();
    using ShutdownFn = void(__cdecl*)();

    void StopScripts();

    void* m_HostFxrLibrary = nullptr;

    InitializeFn m_Initialize = nullptr;
    UpdateFn m_Update = nullptr;

    ConfigureNativeApiFn m_ConfigureNativeApi = nullptr;
    UpdateEntityFn m_UpdateEntity = nullptr;
    DestroyScriptFn m_DestroyScript = nullptr;

    GetUpdateCountFn m_GetUpdateCount = nullptr;
    GetLastDeltaTimeFn m_GetLastDeltaTime = nullptr;
    ShutdownFn m_Shutdown = nullptr;

    std::unordered_set<std::uint64_t> m_ActiveScripts;

    bool m_WasPlaying = false;
    bool m_Initialized = false;
};