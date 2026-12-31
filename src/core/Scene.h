#pragma once
#include <string>
#include <vector>
#include <algorithm>
#ifndef GLM_ENABLE_EXPERIMENTAL
#define GLM_ENABLE_EXPERIMENTAL
#endif

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <glm/gtx/quaternion.hpp>
#include <cstdint>
#include <unordered_map>
#include <entt/entity/registry.hpp>
#include <unordered_set>

enum class PrimitiveType { Cube = 0, Sphere, Cylinder, Capsule, Cone, Plane, Floor, Count };
enum class SelectionKind { None, Object, DirLight, PointLight, SpotLight, AreaLight, Camera };
enum class PlayState { Stopped, Playing, Paused };

struct PhysicsBody {
    glm::vec3 velocity = glm::vec3(0.0f);
    bool useGravity = false;
    bool isKinematic = false;
    float restitution = 0.3f;
    uint32_t bodyId = UINT32_MAX;
};

struct SceneObject {
    int id = 0;
    std::string name;
    PrimitiveType type = PrimitiveType::Cube;
    glm::mat4 model = glm::mat4(1.0f);
    glm::vec3 color = glm::vec3(1.0f);
    PhysicsBody physics;
    std::string albedoPath;
    glm::vec3 albedoTint = glm::vec3(1.0f);
    float roughness = 0.5f;
    float metallic = 0.0f;
};

// Постоянный ID сущности
using EntityID = std::uint64_t;

struct IDComponent {
    EntityID id = 0;
};

// Имя сущности
struct TagComponent {
    std::string tag = "Entity";
};

// Положение, вращение и масштаб
struct TransformComponent {
    glm::vec3 position = glm::vec3(0.0f);
    glm::vec3 rotation = glm::vec3(0.0f); // В градусах
    glm::vec3 scale = glm::vec3(1.0f);
    bool dirty = false;

    // C# Script
    struct ScriptComponent {
        std::string className;
        bool enabled = true;
    };

    glm::mat4 GetMatrix() const {
        glm::mat4 matrix = glm::translate(
            glm::mat4(1.0f), position
        );

        matrix = glm::rotate(
            matrix, glm::radians(rotation.x), glm::vec3(1, 0, 0)
        );

        matrix = glm::rotate(
            matrix, glm::radians(rotation.y), glm::vec3(0, 1, 0)
        );

        matrix = glm::rotate(
            matrix, glm::radians(rotation.z), glm::vec3(0, 0, 1)
        );

        return glm::scale(matrix, scale);
    }

    bool SetFromMatrix(const glm::mat4& matrix) {
        glm::vec3 skew;
        glm::vec4 perspective;
        glm::quat orientation;

        if (!glm::decompose(matrix, scale, orientation, position, skew, perspective)) {
            position = glm::vec3(matrix[3]);
            scale = glm::vec3(
                glm::length(glm::vec3(matrix[0])),
                glm::length(glm::vec3(matrix[1])),
                glm::length(glm::vec3(matrix[2]))
            );
            rotation = glm::vec3(0.0f);
            dirty = false;
            return false;
        }

        rotation = glm::degrees(glm::eulerAngles(orientation));
        dirty = false;
        return true;
    }
};

// C# Script
struct ScriptComponent {
    std::string className;
    bool enabled = true;
};


struct DirectionalLight {
    glm::vec3 direction = glm::vec3(-0.5f, -1.0f, -0.3f);
    glm::vec3 color = glm::vec3(1.0f);
};

struct PointLight {
    glm::vec3 position = glm::vec3(2.5f, 3.5f, 2.5f);
    glm::vec3 color = glm::vec3(1.0f, 0.75f, 0.45f);
    float radius = 10.0f;
    float intensity = 2.0f;
    bool enabled = true;
};

struct SpotLight {
    glm::vec3 position = glm::vec3(0.0f, 6.0f, 2.0f);
    glm::vec3 direction = glm::vec3(0.0f, -1.0f, -0.5f);
    glm::vec3 color = glm::vec3(1.0f, 0.9f, 0.7f);
    float radius = 15.0f;
    float intensity = 3.0f;
    float innerAngle = 18.0f;
    float outerAngle = 35.0f;
    bool enabled = true;
};

struct AreaLight {
    glm::vec3 position = glm::vec3(0.0f, 5.0f, 0.0f);
    glm::vec3 direction = glm::vec3(0.0f, -1.0f, 0.0f);
    glm::vec3 color = glm::vec3(0.8f, 0.9f, 1.0f);
    float radius = 12.0f;
    float intensity = 2.0f;
    float size = 2.0f;
    bool enabled = true;
};

struct CameraEntity {
    std::string name = "Camera";
    glm::vec3 position = glm::vec3(6.0f, 4.0f, 8.0f);
    float yaw = -120.0f, pitch = -15.0f;
    float fov = 60.0f, nearZ = 0.1f, farZ = 1000.0f;

    glm::vec3 GetForward() const {
        float y = glm::radians(yaw), p = glm::radians(pitch);
        return glm::normalize(glm::vec3(cos(p) * cos(y), sin(p), cos(p) * sin(y)));
    }
    glm::mat4 GetViewMatrix() const {
        return glm::lookAt(position, position + GetForward(), glm::vec3(0.0f, 1.0f, 0.0f));
    }
};

inline void GetLocalAABB(PrimitiveType type, glm::vec3& mn, glm::vec3& mx) {
    switch (type) {
    case PrimitiveType::Cube:     mn = { -1,-1,-1 }; mx = { 1,1,1 }; break;
    case PrimitiveType::Sphere:   mn = { -1,-1,-1 }; mx = { 1,1,1 }; break;
    case PrimitiveType::Cylinder: mn = { -1,-1,-1 }; mx = { 1,1,1 }; break;
    case PrimitiveType::Capsule:  mn = { -0.6f,-1,-0.6f }; mx = { 0.6f,1,0.6f }; break;
    case PrimitiveType::Cone:     mn = { -1,-1,-1 }; mx = { 1,1,1 }; break;
    case PrimitiveType::Plane:    mn = { -1,-0.01f,-1 }; mx = { 1,0.01f,1 }; break;
    case PrimitiveType::Floor:    mn = { -20,-0.01f,-20 }; mx = { 20,0.01f,20 }; break;
    default:                      mn = { -1,-1,-1 }; mx = { 1,1,1 }; break;
    }
}

inline bool RayAABB(const glm::vec3& o, const glm::vec3& d, const glm::vec3& mn, const glm::vec3& mx, float& tHit) {
    float tmin = 0.001f, tmax = 1e9f;
    for (int i = 0; i < 3; ++i) {
        if (glm::abs(d[i]) < 1e-6f) {
            if (o[i] < mn[i] || o[i] > mx[i]) return false;
        }
        else {
            float inv = 1.0f / d[i];
            float t1 = (mn[i] - o[i]) * inv, t2 = (mx[i] - o[i]) * inv;
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1); tmax = std::min(tmax, t2);
            if (tmin > tmax) return false;
        }
    }
    tHit = tmin;
    return true;
}

struct Scene {
private:
    entt::registry m_Registry;
    EntityID m_NextEntityID = 1;
    std::unordered_map<int, EntityID> m_ObjectEntityIDs;
    std::unordered_map<EntityID, entt::entity> m_EntityByID;

public:
    entt::registry& GetRegistry() {
        return m_Registry;
    }

    const entt::registry& GetRegistry() const {
        return m_Registry;
    }

    // Создаёт ECS-сущность для настоящего объекта сцены
    entt::entity RegisterObjectEntity(const SceneObject& object) {
        auto it = m_ObjectEntityIDs.find(object.id);

        if (it != m_ObjectEntityIDs.end()) {
            entt::entity entity = FindEntity(it->second);

            if (entity != entt::null) {
                m_Registry.get<TagComponent>(entity).tag = object.name;

                auto& transform = m_Registry.get<TransformComponent>(entity);

                if (!transform.dirty)
                    transform.SetFromMatrix(object.model);
                return entity;
            }

            m_ObjectEntityIDs.erase(it);
        }

        entt::entity entity = CreateEntity(object.name);

        EntityID entityID = GetEntityID(entity);
        m_ObjectEntityIDs[object.id] = entityID;

        m_Registry.get<TransformComponent>(entity).SetFromMatrix(object.model);

        return entity;
    }

    // Получает ECS ID по старому ID объекта
    EntityID GetObjectEntityID(int objectID) const {
        auto it = m_ObjectEntityIDs.find(objectID);

        return it != m_ObjectEntityIDs.end() ? it->second : 0;
    }

    // Передаёт изменения Transform из ECS в SceneObject
    bool SyncObjectFromECS(SceneObject& object) {
        EntityID id = GetObjectEntityID(object.id);

        if (id == 0)
            return false;

        entt::entity entity = FindEntity(id);

        if (entity == entt::null)
            return false;

        auto* transform = m_Registry.try_get<TransformComponent>(entity);

        if (!transform || !transform->dirty)
            return false;

        object.model = transform->GetMatrix();

        transform->dirty = false;

        return true;
    }

    // Удаляет ECS-сущность, связанную с объектом
    bool DestroyObjectEntity(int objectID) {
        auto it = m_ObjectEntityIDs.find(objectID);

        if (it == m_ObjectEntityIDs.end())
            return false;

        DestroyEntity(it->second);
        m_ObjectEntityIDs.erase(it);

        return true;
    }

    // Синхронизирует все реальные объекты сцены с ECS
    void SyncObjectsToECS() {
        std::unordered_set<int> aliveObjects;

        for (const auto& object : objects) {
            aliveObjects.insert(object.id);
            RegisterObjectEntity(object);
        }

        std::vector<int> removedObjects;

        for (const auto& [objectID, entityID] : m_ObjectEntityIDs) {
            if (aliveObjects.find(objectID) == aliveObjects.end())
                removedObjects.push_back(objectID);
        }

        for (int objectID : removedObjects)
            DestroyObjectEntity(objectID);
    }

    // Создание сущности с базовыми компонентами
    entt::entity CreateEntity(const std::string& name = "Entity") {
        entt::entity entity = m_Registry.create();

        EntityID id = m_NextEntityID++;

        m_Registry.emplace<IDComponent>(entity, IDComponent{ id });
        m_Registry.emplace<TagComponent>(entity, TagComponent{ name });
        m_Registry.emplace<TransformComponent>(entity);

        m_EntityByID.emplace(id, entity);

        return entity;
    }

    // Поиск сущности по постоянному ID
    entt::entity FindEntity(EntityID id) const {
        auto it = m_EntityByID.find(id);

        if (it == m_EntityByID.end())
            return entt::null;

        if (!m_Registry.valid(it->second))
            return entt::null;

        return it->second;
    }

    // Получение постоянного ID по сущности
    EntityID GetEntityID(entt::entity entity) const {
        if (!m_Registry.valid(entity))
            return 0;

        const auto* component = m_Registry.try_get<IDComponent>(entity);

        return component ? component->id : 0;
    }

    // Удаление сущности по постоянному ID
    bool DestroyEntity(EntityID id) {
        auto it = m_EntityByID.find(id);

        if (it == m_EntityByID.end())
            return false;

        if (m_Registry.valid(it->second))
            m_Registry.destroy(it->second);

        m_EntityByID.erase(it);

        return true;
    }

    // Старая система пока остаётся без изменений
    std::vector<SceneObject> objects;
    std::vector<PointLight> pointLights;
    std::vector<SpotLight> spotLights;
    std::vector<AreaLight> areaLights;
    std::vector<CameraEntity> cameras;

    int activeCameraIndex = -1;
    PlayState playState = PlayState::Stopped;
    std::vector<glm::mat4> savedModels;
    std::vector<glm::vec3> savedVelocities;

    SelectionKind selectedKind = SelectionKind::None;
    int selectedIndex = -1;
    int nextId = 1;

    int AddObject(const std::string& name, PrimitiveType type, const glm::mat4& model,
        const glm::vec3& color = glm::vec3(1.0f)) {
        SceneObject o;
        o.id = nextId++;
        o.name = name;
        o.type = type;
        o.model = model;
        o.color = color;
        o.physics.useGravity = (type != PrimitiveType::Floor && type != PrimitiveType::Plane); 
        o.albedoTint = color;
        objects.push_back(o);
        RegisterObjectEntity(objects.back());
        return (int)objects.size() - 1;
    }

    void AddDefaultPointLight() {
        PointLight pl;
        pl.position = glm::vec3(2.5f, 3.5f, 2.5f);
        pl.color = glm::vec3(1.0f, 0.75f, 0.45f);
        pl.radius = 10.0f;
        pl.intensity = 2.0f;
        pl.enabled = true;
        pointLights.push_back(pl);
    }

    void AddDefaultSpotLight() {
        SpotLight sl;
        sl.position = glm::vec3(0.0f, 6.0f, 2.0f);
        sl.direction = glm::vec3(0.0f, -1.0f, -0.5f);
        sl.color = glm::vec3(1.0f, 0.9f, 0.7f);
        sl.radius = 15.0f;
        sl.intensity = 3.0f;
        sl.innerAngle = 18.0f;
        sl.outerAngle = 35.0f;
        sl.enabled = true;
        spotLights.push_back(sl);
    }

    void AddDefaultAreaLight() {
        AreaLight al;
        al.position = glm::vec3(0.0f, 5.0f, 0.0f);
        al.direction = glm::vec3(0.0f, -1.0f, 0.0f);
        al.color = glm::vec3(0.8f, 0.9f, 1.0f);
        al.radius = 12.0f;
        al.intensity = 2.0f;
        al.size = 2.0f;
        al.enabled = true;
        areaLights.push_back(al);
    }

    int AddCamera() {
        CameraEntity c;
        c.name = "Camera " + std::to_string(cameras.size() + 1);
        c.position = glm::vec3(6.0f, 4.0f, 8.0f);
        cameras.push_back(c);
        return (int)cameras.size() - 1;
    }
};