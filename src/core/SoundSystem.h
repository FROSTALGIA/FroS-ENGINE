#pragma once
#include <string>
#include <glm/glm.hpp>

class SoundSystem {
public:
    static bool Init();
    static void Shutdown();

    static bool PlayOnce(const std::string& path);
    static bool Play3D(const std::string& path, float x, float y, float z);

    static void StopAll();
    static void Update();
    static void SetMasterVolume(float v);
    static float GetMasterVolume();

    // Обновлять каждый кадр: позиция/направление слушателя (камеры)
    static void UpdateListener(const glm::vec3& pos, const glm::vec3& fwd, const glm::vec3& up);
};