#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include "core/SoundSystem.h"
#include "core/Logger.h"
#include "core/Config.h"
#include "core/VFS.h"
#include <vector>
#include <limits>
#include <algorithm>

struct PlayingSound {
    std::vector<uint8_t> bytes;
    ma_decoder* decoder = nullptr;
    ma_sound* sound = nullptr;
};

static ma_engine g_Engine;
static bool      g_EngineInit = false;
static std::vector<PlayingSound*> g_Playing;

static void DestroyPlayingSound(PlayingSound* ps) {
    if (!ps) return;

    // Сначала освобождаем звук
    if (ps->sound) {
        ma_sound_stop(ps->sound);
        ma_sound_uninit(ps->sound);
        delete ps->sound;
        ps->sound = nullptr;
    }

    // Затем декодер
    if (ps->decoder) {
        ma_decoder_uninit(ps->decoder);
        delete ps->decoder;
        ps->decoder = nullptr;
    }

    delete ps;
}

// Глобально рядом с g_Engine:
static ma_context g_Context;
static bool       g_ContextInit = false;

bool SoundSystem::Init() {
    if (g_EngineInit) return true;

    // 1) Создаём контекст с явным выбором бэкенда DirectSound.
    //    Порядок в массиве = приоритет. Можно добавить wasapi как fallback,
    //    если dsound почему-то не заведётся.
    ma_backend backends[] = { ma_backend_dsound, ma_backend_wasapi };
    ma_context_config ctxCfg = ma_context_config_init();

    ma_result r = ma_context_init(backends, sizeof(backends) / sizeof(backends[0]), &ctxCfg, &g_Context);
    if (r != MA_SUCCESS) {
        FROS_LOG_WARN("ma_context_init failed: %d", (int)r);
        return false;
    }
    g_ContextInit = true;

    // 2) Инициализируем движок, передавая ему уже готовый контекст.
    ma_engine_config engineCfg = ma_engine_config_init();
    engineCfg.pContext = &g_Context;

    r = ma_engine_init(&engineCfg, &g_Engine);
    if (r != MA_SUCCESS) {
        FROS_LOG_WARN("ma_engine_init failed: %d", (int)r);
        ma_context_uninit(&g_Context);
        g_ContextInit = false;
        return false;
    }

    g_EngineInit = true;
    FROS_LOG_INFO("miniaudio initialized (DirectSound backend).");
    return true;
}

void SoundSystem::Shutdown() {
    if (!g_EngineInit) return;

    StopAll();

    // 1. Уничтожаем аудиодвижок
    ma_engine_uninit(&g_Engine);
    g_EngineInit = false;

    // 2. Уничтожаем внешний контекст
    if (g_ContextInit) {
        ma_context_uninit(&g_Context);
        g_ContextInit = false;
    }

    FROS_LOG_INFO("miniaudio shutdown.");
}

void SoundSystem::Update() {
    if (!g_EngineInit) return;

    auto it = g_Playing.begin();

    while (it != g_Playing.end()) {
        PlayingSound* ps = *it;

        if (ps && ps->sound && ma_sound_at_end(ps->sound)) {
            it = g_Playing.erase(it);
            DestroyPlayingSound(ps);
        }
        else {
            ++it;
        }
    }
}

static bool playFromMemory(const std::string& path, bool spatial3D, float x, float y, float z) {
    if (!g_EngineInit && !SoundSystem::Init()) return false;

    std::vector<uint8_t> bytes;
    if (!VFS::Get().ReadBytes(path, bytes)) {
        FROS_LOG_WARN("SoundSystem: '%s' not found", path.c_str());
        return false;
    }

    auto* ps = new PlayingSound();
    ps->bytes = std::move(bytes);

    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 0, 0);
    ps->decoder = new ma_decoder();
    ma_result r = ma_decoder_init_memory(ps->bytes.data(), ps->bytes.size(), &cfg, ps->decoder);
    if (r != MA_SUCCESS) {
        FROS_LOG_WARN("SoundSystem: decoder init failed '%s' (%d)", path.c_str(), (int)r);
        delete ps->decoder;
        delete ps;
        return false;
    }

    ps->sound = new ma_sound();
    r = ma_sound_init_from_data_source(&g_Engine, ps->decoder, 0, nullptr, ps->sound);
    if (r != MA_SUCCESS) {
        FROS_LOG_WARN("SoundSystem: sound init failed '%s' (%d)", path.c_str(), (int)r);
        ma_decoder_uninit(ps->decoder);
        delete ps->decoder;
        delete ps->sound;
        delete ps;
        return false;
    }

    if (spatial3D) {
        ma_sound_set_spatialization_enabled(ps->sound, MA_TRUE);
        ma_sound_set_position(ps->sound, x, y, z);
        ma_sound_set_attenuation_model(ps->sound, ma_attenuation_model_inverse);
    }

    g_Playing.push_back(ps);

    ma_sound_start(ps->sound);
    return true;
}

bool SoundSystem::PlayOnce(const std::string& path) {
    bool ok = playFromMemory(path, false, 0, 0, 0);
    if (ok) FROS_LOG_INFO("Playing sound: %s", path.c_str());
    return ok;
}

bool SoundSystem::Play3D(const std::string& path, float x, float y, float z) {
    bool ok = playFromMemory(path, true, x, y, z);
    if (ok) FROS_LOG_INFO("Playing 3D sound: %s at (%.1f, %.1f, %.1f)", path.c_str(), x, y, z);
    return ok;
}

void SoundSystem::StopAll() {
    if (!g_EngineInit) return;

    for (auto* ps : g_Playing) {
        DestroyPlayingSound(ps);
    }

    g_Playing.clear();
}

void SoundSystem::SetMasterVolume(float v) {
    if (!g_EngineInit) return;
    v = std::clamp(v, 0.0f, 1.0f);
    ma_engine_set_volume(&g_Engine, v);
}

float SoundSystem::GetMasterVolume() {
    if (!g_EngineInit) return 1.0f;
    return ma_engine_get_volume(&g_Engine);
}

void SoundSystem::UpdateListener(const glm::vec3& pos, const glm::vec3& fwd, const glm::vec3& up) {
    if (!g_EngineInit) return;
    ma_engine_listener_set_position(&g_Engine, 0, pos.x, pos.y, pos.z);
    ma_engine_listener_set_direction(&g_Engine, 0, fwd.x, fwd.y, fwd.z);
    ma_engine_listener_set_world_up(&g_Engine, 0, up.x, up.y, up.z);
}