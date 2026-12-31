#pragma once
#include <fstream>
#include <sstream>
#include <iomanip>
#include <string>
#include <filesystem>
#include "core/Scene.h"
#include "core/Logger.h"
#include "core/Config.h"
#include "core/VFS.h"

class SceneIO {
public:
    static std::filesystem::path ResolvePath(const std::string& name) {
        std::filesystem::path p(name);
        if (p.is_absolute()) return p;
        return EngineConfig::GetProjectDir() / p;
    }

    static bool Save(const Scene& scene, const DirectionalLight& light, const std::string& filename) {
        auto path = ResolvePath(filename);
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream out(path);
        if (!out.is_open()) {
            FROS_LOG_ERR("SceneIO::Save: cannot open '%s'", EngineConfig::PathToUtf8(path).c_str());
            return false;
        }

        out << std::setprecision(9); // 9 significant digits для float — сохраняет точность матриц

        out << "FROS_SCENE 4\n";
        out << "SUN " << light.direction.x << " " << light.direction.y << " " << light.direction.z << " "
            << light.color.x << " " << light.color.y << " " << light.color.z << "\n";
        out << "ACTIVECAM " << scene.activeCameraIndex << "\n";

        out << "CAMERAS " << scene.cameras.size() << "\n";
        for (const auto& c : scene.cameras) {
            out << "CAMERA " << std::quoted(c.name) << " "
                << c.position.x << " " << c.position.y << " " << c.position.z << " "
                << c.yaw << " " << c.pitch << " "
                << c.fov << " " << c.nearZ << " " << c.farZ << "\n";
        }

        out << "POINTLIGHTS " << scene.pointLights.size() << "\n";
        for (const auto& pl : scene.pointLights) {
            out << "POINTLIGHT " << pl.position.x << " " << pl.position.y << " " << pl.position.z << " "
                << pl.color.x << " " << pl.color.y << " " << pl.color.z << " "
                << pl.radius << " " << pl.intensity << " " << (pl.enabled ? 1 : 0) << "\n";
        }

        out << "SPOTLIGHTS " << scene.spotLights.size() << "\n";
        for (const auto& sl : scene.spotLights) {
            out << "SPOTLIGHT " << sl.position.x << " " << sl.position.y << " " << sl.position.z << " "
                << sl.direction.x << " " << sl.direction.y << " " << sl.direction.z << " "
                << sl.color.x << " " << sl.color.y << " " << sl.color.z << " "
                << sl.radius << " " << sl.intensity << " "
                << sl.innerAngle << " " << sl.outerAngle << " " << (sl.enabled ? 1 : 0) << "\n";
        }

        out << "AREALIGHTS " << scene.areaLights.size() << "\n";
        for (const auto& al : scene.areaLights) {
            out << "AREALIGHT " << al.position.x << " " << al.position.y << " " << al.position.z << " "
                << al.direction.x << " " << al.direction.y << " " << al.direction.z << " "
                << al.color.x << " " << al.color.y << " " << al.color.z << " "
                << al.radius << " " << al.intensity << " " << al.size << " " << (al.enabled ? 1 : 0) << "\n";
        }

        out << "OBJECTS " << scene.objects.size() << "\n";
        for (const auto& obj : scene.objects) {
            out << "OBJECT " << (int)obj.type << " " << std::quoted(obj.name);
            for (int cc = 0; cc < 4; ++cc) for (int rr = 0; rr < 4; ++rr) out << " " << obj.model[cc][rr];
            out << " " << obj.color.r << " " << obj.color.g << " " << obj.color.b;
            out << " " << (obj.physics.useGravity ? 1 : 0)
                << " " << obj.physics.velocity.x << " " << obj.physics.velocity.y << " " << obj.physics.velocity.z
                << " " << obj.physics.restitution;
            out << " " << (obj.albedoPath.empty() ? "-" : obj.albedoPath);
            out << " " << obj.albedoTint.r << " " << obj.albedoTint.g << " " << obj.albedoTint.b;
            out << " " << obj.roughness << " " << obj.metallic;
            out << " " << (obj.physics.isKinematic ? 1 : 0); // новая опциональная колонка в конце
            out << "\n";
        }

        FROS_LOG_INFO("Scene saved: %s (%zu obj, %zu point, %zu spot, %zu area, %zu cams)",
            EngineConfig::PathToUtf8(path).c_str(), scene.objects.size(), scene.pointLights.size(),
            scene.spotLights.size(), scene.areaLights.size(), scene.cameras.size());
        return true;
    }

    static bool Load(Scene& scene, DirectionalLight& light, const std::string& filename) {
        std::string content;
        if (!VFS::Get().ReadText(filename, content)) {
            FROS_LOG_ERR("SceneIO::Load: '%s' not found (VFS)", filename.c_str());
            return false;
        }

        std::istringstream in(content);
        std::string line;
        if (!std::getline(in, line) || line.find("FROS_SCENE") == std::string::npos) {
            FROS_LOG_ERR("SceneIO::Load: bad header");
            return false;
        }

        Scene loaded;
        DirectionalLight loadedLight;

        while (std::getline(in, line)) {
            std::istringstream iss(line);
            std::string tag;
            if (!(iss >> tag)) continue;

            if (tag == "SUN") {
                iss >> loadedLight.direction.x >> loadedLight.direction.y >> loadedLight.direction.z
                    >> loadedLight.color.x >> loadedLight.color.y >> loadedLight.color.z;
            }
            else if (tag == "ACTIVECAM") {
                iss >> loaded.activeCameraIndex;
            }
            else if (tag == "CAMERA") {
                CameraEntity c;
                iss >> std::quoted(c.name) >> c.position.x >> c.position.y >> c.position.z
                    >> c.yaw >> c.pitch >> c.fov >> c.nearZ >> c.farZ;
                loaded.cameras.push_back(c);
            }
            else if (tag == "POINTLIGHT") {
                PointLight pl; int en = 1;
                iss >> pl.position.x >> pl.position.y >> pl.position.z
                    >> pl.color.x >> pl.color.y >> pl.color.z
                    >> pl.radius >> pl.intensity >> en;
                pl.enabled = en != 0;
                loaded.pointLights.push_back(pl);
            }
            else if (tag == "SPOTLIGHT") {
                SpotLight sl; int en = 1;
                iss >> sl.position.x >> sl.position.y >> sl.position.z
                    >> sl.direction.x >> sl.direction.y >> sl.direction.z
                    >> sl.color.x >> sl.color.y >> sl.color.z
                    >> sl.radius >> sl.intensity >> sl.innerAngle >> sl.outerAngle >> en;
                sl.enabled = en != 0;
                loaded.spotLights.push_back(sl);
            }
            else if (tag == "AREALIGHT") {
                AreaLight al; int en = 1;
                iss >> al.position.x >> al.position.y >> al.position.z
                    >> al.direction.x >> al.direction.y >> al.direction.z
                    >> al.color.x >> al.color.y >> al.color.z
                    >> al.radius >> al.intensity >> al.size >> en;
                al.enabled = en != 0;
                loaded.areaLights.push_back(al);
            }
            else if (tag == "OBJECT") {
                int typeId = 0; std::string name;
                if (!(iss >> typeId >> std::quoted(name))) continue;
                SceneObject obj;
                obj.id = loaded.nextId++;
                obj.name = name;
                obj.type = (PrimitiveType)typeId;
                for (int cc = 0; cc < 4; ++cc) for (int rr = 0; rr < 4; ++rr) iss >> obj.model[cc][rr];
                iss >> obj.color.r >> obj.color.g >> obj.color.b;
                int ug = 0;
                if (iss >> ug) {
                    obj.physics.useGravity = (ug != 0);
                    iss >> obj.physics.velocity.x >> obj.physics.velocity.y >> obj.physics.velocity.z
                        >> obj.physics.restitution;
                }
                std::string albPath;
                if (iss >> albPath) {
                    obj.albedoPath = (albPath == "-") ? "" : albPath;
                    iss >> obj.albedoTint.r >> obj.albedoTint.g >> obj.albedoTint.b;
                    iss >> obj.roughness >> obj.metallic;
                }
                int kin = 0;
                if (iss >> kin) obj.physics.isKinematic = (kin != 0); // опционально — старые файлы не имеют этого поля
                loaded.objects.push_back(obj);
            }
        }

        loaded.playState = PlayState::Stopped;
        loaded.savedModels.clear();
        loaded.savedVelocities.clear();
        loaded.selectedKind = SelectionKind::None;
        loaded.selectedIndex = -1;
        if (loaded.activeCameraIndex >= (int)loaded.cameras.size()) loaded.activeCameraIndex = -1;

        scene = std::move(loaded);
        light = loadedLight;
        FROS_LOG_INFO("Scene loaded: %s (%zu obj, %zu cams)",
            filename.c_str(), scene.objects.size(), scene.cameras.size());
        return true;
    }
};