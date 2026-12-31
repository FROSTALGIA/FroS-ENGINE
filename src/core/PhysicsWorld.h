#pragma once
#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <cstdint>
#include "core/Scene.h"

class PhysicsWorld {
public:
    static PhysicsWorld& Get() { static PhysicsWorld inst; return inst; }

    // Публичная константа — Jolt default max linear velocity.
    // Всё, что выше — клампится.
    static constexpr float kMaxLinearVelocity = 500.0f;

    bool Init();
    void Shutdown();
    void Step(Scene& scene, float dt);

    uint32_t CreateBody(const SceneObject& obj);
    void DestroyBody(uint32_t bodyId);
    void SyncFromPhysics(SceneObject& obj);
    int RayCast(const glm::vec3& origin, const glm::vec3& dir, float maxDist);

    // Безопасно поставить velocity на живое тело (используется редактором в Play mode).
    // Клампит значение и активирует тело.
    void SetBodyVelocity(uint32_t bodyId, const glm::vec3& velocity);
    void SetBodyTransform(uint32_t bodyId, const glm::mat4& model);
private:
    PhysicsWorld() = default;

    JPH::TempAllocatorImpl* m_TempAlloc = nullptr;
    JPH::JobSystemThreadPool* m_JobSystem = nullptr;
    JPH::PhysicsSystem* m_System = nullptr;
    bool m_Init = false;

    JPH::BodyID CreateShapeFor(PrimitiveType type, const glm::mat4& model,
        JPH::EMotionType motionType, float gravityFactor,
        const glm::vec3& initialVelocity);

    static glm::vec3 ClampVelocity(const glm::vec3& v);
};