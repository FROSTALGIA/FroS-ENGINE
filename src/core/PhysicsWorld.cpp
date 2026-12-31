#include "core/PhysicsWorld.h"
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/EPhysicsUpdateError.h>
#include "core/Logger.h"
#include <cstdarg>
#include <cstdio>
#include <algorithm>
#include <cmath>
#include <thread>
#include <exception>
#include <limits>
#include <memory>

namespace Layers {
    static constexpr JPH::ObjectLayer NON_MOVING = 0;
    static constexpr JPH::ObjectLayer MOVING = 1;
    static constexpr JPH::ObjectLayer NUM_LAYERS = 2;
};

namespace BroadPhaseLayers {
    static constexpr JPH::BroadPhaseLayer NON_MOVING(0);
    static constexpr JPH::BroadPhaseLayer MOVING(1);
    static constexpr JPH::uint NUM_LAYERS = 2;
};

class BPLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface {
public:
    BPLayerInterfaceImpl() {
        mObjectToBroadPhase[Layers::NON_MOVING] = BroadPhaseLayers::NON_MOVING;
        mObjectToBroadPhase[Layers::MOVING] = BroadPhaseLayers::MOVING;
    }
    JPH::uint GetNumBroadPhaseLayers() const override { return BroadPhaseLayers::NUM_LAYERS; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer inLayer) const override {
        return mObjectToBroadPhase[inLayer];
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer) const override { return "layer"; }
#endif
private:
    JPH::BroadPhaseLayer mObjectToBroadPhase[Layers::NUM_LAYERS];
};

class ObjectVsBroadPhaseLayerFilterImpl final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::BroadPhaseLayer inLayer2) const override {
        switch (inLayer1) {
        case Layers::NON_MOVING: return inLayer2 == BroadPhaseLayers::MOVING;
        case Layers::MOVING:     return true;
        default: return false;
        }
    }
};

class ObjectLayerPairFilterImpl final : public JPH::ObjectLayerPairFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer inObject1, JPH::ObjectLayer inObject2) const override {
        switch (inObject1) {
        case Layers::NON_MOVING: return inObject2 == Layers::MOVING;
        case Layers::MOVING:     return true;
        default: return false;
        }
    }
};

static BPLayerInterfaceImpl g_BPInterface;
static ObjectVsBroadPhaseLayerFilterImpl g_ObjVsBP;
static ObjectLayerPairFilterImpl g_ObjPair;

static void JoltTrace(const char* inFMT, ...) {
    va_list list;
    va_start(list, inFMT);
    char buffer[1024];
    vsnprintf(buffer, sizeof(buffer), inFMT, list);
    va_end(list);
    FROS_LOG_VERBOSE("[JOLT] %s", buffer);
}

static bool s_JoltRegistered = false;

// ============================================================
// Clamp — Jolt default max linear velocity is 500 m/s.
// Всё, что выше — либо улетит в бесконечность, либо словит
// внутренний ассерт Jolt при попытке клампа в симуляции.
// ============================================================
glm::vec3 PhysicsWorld::ClampVelocity(const glm::vec3& v) {
    // NaN/Inf guard
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) {
        return glm::vec3(0.0f);
    }
    float len = glm::length(v);
    if (len > kMaxLinearVelocity) {
        return v * (kMaxLinearVelocity / len);
    }
    return v;
}

bool PhysicsWorld::Init() {
    try {
        if (m_Init) return true;

        if (!s_JoltRegistered) {
            JPH::RegisterDefaultAllocator();
            JPH::Trace = JoltTrace;
            JPH::Factory::sInstance = new JPH::Factory();
            JPH::RegisterTypes();
            s_JoltRegistered = true;
        }

        // Jolt capacity limits.
        constexpr JPH::uint MAX_BODIES = 4096;
        constexpr JPH::uint MAX_BODY_PAIRS = 65536;
        constexpr JPH::uint MAX_CONTACT_CONSTRAINTS = 65536;

        // Calculate the required temporary memory for contact constraints.
        const uint64_t contactBufferBytes =
            static_cast<uint64_t>(MAX_CONTACT_CONSTRAINTS) *
            (
                static_cast<uint64_t>(
                    JPH::ContactConstraintManager::cMaxConstraintSize
                    ) + sizeof(uint32_t)
                );

        // Additional memory for other temporary physics operations.
        const uint64_t tempAllocatorBytes =
            contactBufferBytes + 32ull * 1024ull * 1024ull;

        if (tempAllocatorBytes > std::numeric_limits<JPH::uint>::max()) {
            FROS_LOG_ERR("Jolt: requested TempAllocator size is too large");
            return false;
        }

        auto tempAlloc = std::make_unique<JPH::TempAllocatorImpl>(
            static_cast<JPH::uint>(tempAllocatorBytes)
        );

        FROS_LOG_INFO(
            "Jolt TempAllocator: %.1f MB",
            tempAllocatorBytes / (1024.0 * 1024.0)
        );

        int numThreads = std::max(
            1, (int)std::thread::hardware_concurrency() - 1
        );

        auto jobSystem = std::make_unique<JPH::JobSystemThreadPool>(
            JPH::cMaxPhysicsJobs,
            JPH::cMaxPhysicsBarriers,
            numThreads
        );

        auto system = std::make_unique<JPH::PhysicsSystem>();

        system->Init(
            MAX_BODIES,
            0,
            MAX_BODY_PAIRS,
            MAX_CONTACT_CONSTRAINTS,
            g_BPInterface,
            g_ObjVsBP,
            g_ObjPair
        );

        system->SetGravity(JPH::Vec3(0.0f, -9.81f, 0.0f));

        m_TempAlloc = tempAlloc.release();
        m_JobSystem = jobSystem.release();
        m_System = system.release();

        m_Init = true;

        FROS_LOG_INFO(
            "Jolt Physics initialized (%d worker threads).",
            numThreads
        );

        return true;
    }
    catch (const std::exception& e) {
        FROS_LOG_ERR("PhysicsWorld::Init failed: %s", e.what());
        return false;
    }
    catch (...) {
        FROS_LOG_ERR("PhysicsWorld::Init failed (unknown)");
        return false;
    }
}


void PhysicsWorld::Shutdown() {
    if (!m_Init) return;
    delete m_System;    m_System = nullptr;
    delete m_JobSystem; m_JobSystem = nullptr;
    delete m_TempAlloc; m_TempAlloc = nullptr;
    m_Init = false;
    FROS_LOG_INFO("Jolt Physics shutdown.");
}

JPH::BodyID PhysicsWorld::CreateShapeFor(
    PrimitiveType type,
    const glm::mat4& model,
    JPH::EMotionType motionType,
    float gravityFactor,
    const glm::vec3& initialVelocity)
{
    glm::vec3 sc(
        glm::length(glm::vec3(model[0])),
        glm::length(glm::vec3(model[1])),
        glm::length(glm::vec3(model[2]))
    );
    glm::vec3 pos(model[3]);

    // Position guard — если объект уехал далеко, обнуляем Y или пишем NaN.
    if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) {
        pos = glm::vec3(0.0f);
    }

    glm::vec3 mn, mx;
    GetLocalAABB(type, mn, mx);
    glm::vec3 halfLocal = (mx - mn) * 0.5f;
    glm::vec3 half = halfLocal * sc;

    // Полу-размеры должны быть положительными
    half.x = std::max(half.x, 0.01f);
    half.y = std::max(half.y, 0.01f);
    half.z = std::max(half.z, 0.01f);

    JPH::ShapeRefC shape;
    switch (type) {
    case PrimitiveType::Cube:
    case PrimitiveType::Floor:
    case PrimitiveType::Plane:
        shape = new JPH::BoxShape(JPH::Vec3(half.x, half.y, half.z));
        break;
    case PrimitiveType::Sphere:
        shape = new JPH::SphereShape(half.x);
        break;
    case PrimitiveType::Capsule: {
        float radius = half.x;
        float cylHalf = std::max(0.01f, half.y - radius);
        shape = new JPH::CapsuleShape(cylHalf, radius);
        break;
    }
    case PrimitiveType::Cylinder:
        shape = new JPH::CylinderShape(half.y, half.x);
        break;
    case PrimitiveType::Cone:
        shape = new JPH::CylinderShape(half.y, half.x);
        break;
    default:
        shape = new JPH::BoxShape(JPH::Vec3(1, 1, 1));
        break;
    }

    // --- Извлекаем поворот из модели (без scale) ---
    glm::mat3 rotMat(
        glm::normalize(glm::vec3(model[0])),
        glm::normalize(glm::vec3(model[1])),
        glm::normalize(glm::vec3(model[2]))
    );
    glm::quat q = glm::quat_cast(rotMat);
    JPH::Quat rot(q.x, q.y, q.z, q.w);

    JPH::BodyCreationSettings settings(
        shape,
        JPH::RVec3(pos.x, pos.y, pos.z),
        rot,
        motionType,
        motionType == JPH::EMotionType::Static
        ? Layers::NON_MOVING
        : Layers::MOVING
    );

    settings.mGravityFactor = gravityFactor;

    if (motionType == JPH::EMotionType::Kinematic)
        settings.mCollideKinematicVsNonDynamic = true;

    if (motionType == JPH::EMotionType::Kinematic)
    settings.mCollideKinematicVsNonDynamic = true;
    settings.mFriction = 0.4f;
    settings.mRestitution = 0.2f;
    settings.mLinearDamping = 0.02f;
    settings.mAngularDamping = 0.05f;
    settings.mAllowSleeping = true;

    // КЛЮЧЕВОЙ ФИКС: клампим initial velocity до ±500.
    // Значение -1000 (или любое за пределами Jolt default) — это
    // прямой путь к переполнению внутренних структур Jolt.
    glm::vec3 clampedVel = ClampVelocity(initialVelocity);

    // Лог, если клампили — сразу видно, что пользователь вписал дичь.
    if (glm::length(initialVelocity) > kMaxLinearVelocity + 0.01f) {
        FROS_LOG_WARN("PhysicsWorld: velocity (%.1f, %.1f, %.1f) clamped to (%.1f, %.1f, %.1f) [max %.0f]",
            initialVelocity.x, initialVelocity.y, initialVelocity.z,
            clampedVel.x, clampedVel.y, clampedVel.z, kMaxLinearVelocity);
    }

    settings.mLinearVelocity = JPH::Vec3(clampedVel.x, clampedVel.y, clampedVel.z);

    JPH::EActivation act =
        motionType == JPH::EMotionType::Static
        ? JPH::EActivation::DontActivate
        : JPH::EActivation::Activate;

    return m_System->GetBodyInterface().CreateAndAddBody(settings, act);
}

uint32_t PhysicsWorld::CreateBody(const SceneObject& obj)
{
    if (!m_Init)
        return UINT32_MAX;

    bool isFixed =
        obj.type == PrimitiveType::Floor ||
        obj.type == PrimitiveType::Plane;

    JPH::EMotionType motionType = JPH::EMotionType::Dynamic;

    if (isFixed)
        motionType = JPH::EMotionType::Static;
    else if (obj.physics.isKinematic)
        motionType = JPH::EMotionType::Kinematic;

    float gravityFactor =
        (motionType == JPH::EMotionType::Dynamic &&
            obj.physics.useGravity) ? 1.0f : 0.0f;

    JPH::BodyID id = CreateShapeFor(
        obj.type,
        obj.model,
        motionType,
        gravityFactor,
        obj.physics.velocity
    );

    if (id.IsInvalid())
        return UINT32_MAX;

    return id.GetIndexAndSequenceNumber();
}

void PhysicsWorld::SetBodyTransform(
    uint32_t bodyId,
    const glm::mat4& model)
{
    if (!m_Init || bodyId == UINT32_MAX)
        return;

    JPH::BodyID id(bodyId);

    if (id.IsInvalid())
        return;

    glm::vec3 pos(model[3]);

    if (!std::isfinite(pos.x) ||
        !std::isfinite(pos.y) ||
        !std::isfinite(pos.z))
        return;

    glm::vec3 x(model[0]);
    glm::vec3 y(model[1]);
    glm::vec3 z(model[2]);

    if (glm::length(x) < 0.0001f ||
        glm::length(y) < 0.0001f ||
        glm::length(z) < 0.0001f)
        return;

    glm::mat3 rotMat(
        glm::normalize(x),
        glm::normalize(y),
        glm::normalize(z)
    );

    glm::quat q = glm::normalize(glm::quat_cast(rotMat));

    JPH::Quat rotation(q.x, q.y, q.z, q.w);

    m_System->GetBodyInterface().SetPositionAndRotationWhenChanged(
        id,
        JPH::RVec3(pos.x, pos.y, pos.z),
        rotation,
        JPH::EActivation::Activate
    );
}

void PhysicsWorld::DestroyBody(uint32_t bodyId) {
    if (!m_Init || bodyId == UINT32_MAX) return;
    JPH::BodyID id(bodyId);
    if (!id.IsInvalid()) {
        m_System->GetBodyInterface().RemoveBody(id);
        m_System->GetBodyInterface().DestroyBody(id);
    }
}

void PhysicsWorld::SetBodyVelocity(uint32_t bodyId, const glm::vec3& velocity) {
    if (!m_Init || bodyId == UINT32_MAX) return;
    JPH::BodyID id(bodyId);
    if (id.IsInvalid()) return;

    // Клампим то, что пришло из редактора.
    glm::vec3 clamped = ClampVelocity(velocity);

    // Используем BodyInterface — он сам берёт body lock.
    // НЕ вызываем Body::SetLinearVelocity напрямую (это и есть источник
    // ассерта в MotionProperties::SetLinearVelocity).
    m_System->GetBodyInterface().SetLinearVelocity(id, JPH::Vec3(clamped.x, clamped.y, clamped.z));
    m_System->GetBodyInterface().ActivateBody(id);
}

void PhysicsWorld::SyncFromPhysics(SceneObject& obj) {
    if (!m_Init || obj.physics.bodyId == UINT32_MAX) return;
    JPH::BodyID id(obj.physics.bodyId);
    if (id.IsInvalid()) return;

    JPH::RVec3 pos;
    JPH::Quat rot;
    m_System->GetBodyInterface().GetPositionAndRotation(id, pos, rot);
    JPH::Vec3 linVel = m_System->GetBodyInterface().GetLinearVelocity(id);

    glm::vec3 p(pos.GetX(), pos.GetY(), pos.GetZ());
    glm::vec3 v(linVel.GetX(), linVel.GetY(), linVel.GetZ());

    // Защита от NaN/Inf и экстремальных значений — если физика
    // выдала что-то за пределами разумного, обнуляем и пишем warning.
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) ||
        !std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) {
        FROS_LOG_WARN("SyncFromPhysics: NaN/Inf on '%s' — reset to origin", obj.name.c_str());
        p = glm::vec3(0.0f);
        v = glm::vec3(0.0f);
    }
    else if (glm::length(p) > 100000.0f || glm::length(v) > kMaxLinearVelocity * 2.0f) {
        FROS_LOG_WARN("SyncFromPhysics: extreme state on '%s': pos=(%.0f,%.0f,%.0f) vel=(%.0f,%.0f,%.0f)",
            obj.name.c_str(), p.x, p.y, p.z, v.x, v.y, v.z);
    }

    glm::quat q(rot.GetW(), rot.GetX(), rot.GetY(), rot.GetZ());

    glm::vec3 sc(
        glm::length(glm::vec3(obj.model[0])),
        glm::length(glm::vec3(obj.model[1])),
        glm::length(glm::vec3(obj.model[2]))
    );
    glm::mat4 m = glm::translate(glm::mat4(1.0f), p) * glm::mat4_cast(q);
    m[0] = glm::vec4(glm::normalize(glm::vec3(m[0])) * sc.x, 0.0f);
    m[1] = glm::vec4(glm::normalize(glm::vec3(m[1])) * sc.y, 0.0f);
    m[2] = glm::vec4(glm::normalize(glm::vec3(m[2])) * sc.z, 0.0f);
    obj.model = m;

    obj.physics.velocity = v;
}

void PhysicsWorld::Step(Scene& scene, float dt) {
    if (!m_Init) return;
    if (dt > 1.0f / 30.0f) dt = 1.0f / 30.0f;
    if (dt <= 0.0f) return;

    auto& bodyInterface = m_System->GetBodyInterface();

    // Перемещение Kinematic-объектов
    for (auto& obj : scene.objects) {
        if (obj.physics.bodyId == UINT32_MAX) continue;
        if (!obj.physics.isKinematic) continue;

        JPH::BodyID id(obj.physics.bodyId);
        if (id.IsInvalid()) continue;

        // Получаем скорость тела
        JPH::Vec3 joltVelocity = bodyInterface.GetLinearVelocity(id);

        glm::vec3 velocity(
            joltVelocity.GetX(),
            joltVelocity.GetY(),
            joltVelocity.GetZ()
        );

        velocity = ClampVelocity(velocity);

        // Получаем текущую позицию и поворот
        JPH::RVec3 currentPos;
        JPH::Quat currentRot;

        bodyInterface.GetPositionAndRotation(id, currentPos, currentRot);

        // Вычисляем следующую позицию
        JPH::RVec3 targetPos(
            currentPos.GetX() + velocity.x * dt,
            currentPos.GetY() + velocity.y * dt,
            currentPos.GetZ() + velocity.z * dt
        );

        // Перемещаем Kinematic-тело
        bodyInterface.MoveKinematic(id, targetPos, currentRot, dt);
    }

    // Обновляем физический мир и проверяем ошибки Jolt.
    const JPH::EPhysicsUpdateError updateErrors =
        m_System->Update(dt, 1, m_TempAlloc, m_JobSystem);

    const uint32_t errorBits =
        static_cast<uint32_t>(updateErrors);

    // Не повторяем одинаковые предупреждения каждый кадр.
    static uint32_t lastLoggedErrors = 0;

    if (errorBits != lastLoggedErrors) {

        if (errorBits == 0) {
            lastLoggedErrors = 0;
        }
        else {
            if (errorBits & static_cast<uint32_t>(
                JPH::EPhysicsUpdateError::ManifoldCacheFull)) {
                FROS_LOG_WARN(
                    "Jolt: ManifoldCacheFull!"
                );
            }

            if (errorBits & static_cast<uint32_t>(
                JPH::EPhysicsUpdateError::BodyPairCacheFull)) {
                FROS_LOG_WARN(
                    "Jolt: BodyPairCacheFull!"
                );
            }

            if (errorBits & static_cast<uint32_t>(
                JPH::EPhysicsUpdateError::ContactConstraintsFull)) {
                FROS_LOG_WARN(
                    "Jolt: ContactConstraintsFull!"
                );
            }

            FROS_LOG_WARN(
                "Jolt update errors: 0x%08X | Bodies: %u",
                errorBits,
                m_System->GetNumBodies()
            );

            lastLoggedErrors = errorBits;
        }
    }

    // Синхронизируем объекты со сценой
    for (auto& obj : scene.objects) {
        if (obj.physics.bodyId == UINT32_MAX) continue;
        SyncFromPhysics(obj);
    }
}

int PhysicsWorld::RayCast(const glm::vec3& origin, const glm::vec3& dir, float maxDist) {
    if (!m_Init) return -1;
    JPH::RRayCast ray(
        JPH::RVec3(origin.x, origin.y, origin.z),
        JPH::Vec3(dir.x * maxDist, dir.y * maxDist, dir.z * maxDist)
    );
    JPH::RayCastResult result;
    if (m_System->GetNarrowPhaseQuery().CastRay(ray, result)) {
        return (int)result.mBodyID.GetIndexAndSequenceNumber();
    }
    return -1;
}