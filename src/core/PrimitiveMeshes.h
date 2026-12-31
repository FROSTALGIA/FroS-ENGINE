#pragma once
#include "core/Mesh.h"
#include <glm/glm.hpp>
#include <cmath>

inline MeshData GenerateCube() {
    MeshData m;
    // Front +Z
    m.vertices.push_back({ { -1,-1, 1 },{ 0, 0, 1 },{ 0.7f,0.7f,0.7f },{ 0,1 } });
    m.vertices.push_back({ { 1,-1, 1 },{ 0, 0, 1 },{ 0.7f,0.7f,0.7f },{ 1,1 } });
    m.vertices.push_back({ { 1, 1, 1 },{ 0, 0, 1 },{ 0.7f,0.7f,0.7f },{ 1,0 } });
    m.vertices.push_back({ { -1, 1, 1 },{ 0, 0, 1 },{ 0.7f,0.7f,0.7f },{ 0,0 } });
    // Back -Z
    m.vertices.push_back({ { 1,-1,-1 },{ 0, 0,-1 },{ 0.7f,0.7f,0.7f },{ 0,1 } });
    m.vertices.push_back({ { -1,-1,-1 },{ 0, 0,-1 },{ 0.7f,0.7f,0.7f },{ 1,1 } });
    m.vertices.push_back({ { -1, 1,-1 },{ 0, 0,-1 },{ 0.7f,0.7f,0.7f },{ 1,0 } });
    m.vertices.push_back({ { 1, 1,-1 },{ 0, 0,-1 },{ 0.7f,0.7f,0.7f },{ 0,0 } });
    // Left -X
    m.vertices.push_back({ { -1,-1,-1 },{ -1, 0, 0 },{ 0.7f,0.7f,0.7f },{ 0,1 } });
    m.vertices.push_back({ { -1,-1, 1 },{ -1, 0, 0 },{ 0.7f,0.7f,0.7f },{ 1,1 } });
    m.vertices.push_back({ { -1, 1, 1 },{ -1, 0, 0 },{ 0.7f,0.7f,0.7f },{ 1,0 } });
    m.vertices.push_back({ { -1, 1,-1 },{ -1, 0, 0 },{ 0.7f,0.7f,0.7f },{ 0,0 } });
    // Right +X
    m.vertices.push_back({ { 1,-1, 1 },{ 1, 0, 0 },{ 0.7f,0.7f,0.7f },{ 0,1 } });
    m.vertices.push_back({ { 1,-1,-1 },{ 1, 0, 0 },{ 0.7f,0.7f,0.7f },{ 1,1 } });
    m.vertices.push_back({ { 1, 1,-1 },{ 1, 0, 0 },{ 0.7f,0.7f,0.7f },{ 1,0 } });
    m.vertices.push_back({ { 1, 1, 1 },{ 1, 0, 0 },{ 0.7f,0.7f,0.7f },{ 0,0 } });
    // Top +Y
    m.vertices.push_back({ { -1, 1, 1 },{ 0, 1, 0 },{ 0.7f,0.7f,0.7f },{ 0,1 } });
    m.vertices.push_back({ { 1, 1, 1 },{ 0, 1, 0 },{ 0.7f,0.7f,0.7f },{ 1,1 } });
    m.vertices.push_back({ { 1, 1,-1 },{ 0, 1, 0 },{ 0.7f,0.7f,0.7f },{ 1,0 } });
    m.vertices.push_back({ { -1, 1,-1 },{ 0, 1, 0 },{ 0.7f,0.7f,0.7f },{ 0,0 } });
    // Bottom -Y
    m.vertices.push_back({ { -1,-1,-1 },{ 0,-1, 0 },{ 0.7f,0.7f,0.7f },{ 0,1 } });
    m.vertices.push_back({ { 1,-1,-1 },{ 0,-1, 0 },{ 0.7f,0.7f,0.7f },{ 1,1 } });
    m.vertices.push_back({ { 1,-1, 1 },{ 0,-1, 0 },{ 0.7f,0.7f,0.7f },{ 1,0 } });
    m.vertices.push_back({ { -1,-1, 1 },{ 0,-1, 0 },{ 0.7f,0.7f,0.7f },{ 0,0 } });
    m.indices = {
        0,3,2, 0,2,1,   4,7,6, 4,6,5,   8,11,10, 8,10,9,
        12,15,14, 12,14,13,   16,19,18, 16,18,17,   20,23,22,20,22,21
    };
    return m;
}

inline MeshData GenerateSphere(float radius = 1.0f, int rings = 16, int sectors = 24) {
    MeshData m;
    const float PI = 3.14159265358979323846f;
    for (int r = 0; r <= rings; ++r) {
        float phi = PI * (float)r / (float)rings;
        float sp = sinf(phi), cp = cosf(phi);
        for (int s = 0; s <= sectors; ++s) {
            float theta = 2.0f * PI * (float)s / (float)sectors;
            glm::vec3 n(sp * cosf(theta), cp, sp * sinf(theta));
            float u = (float)s / (float)sectors;
            float v = (float)r / (float)rings;
            m.vertices.push_back({ n * radius, n,{ 0.7f,0.7f,0.7f },{ u, v } });
        }
    }
    for (int r = 0; r < rings; ++r) {
        for (int s = 0; s < sectors; ++s) {
            uint32_t a = (uint32_t)(r * (sectors + 1) + s);
            uint32_t b = a + 1;
            uint32_t c = a + (uint32_t)(sectors + 1);
            uint32_t d = c + 1;
            m.indices.push_back(a); m.indices.push_back(b); m.indices.push_back(c);
            m.indices.push_back(b); m.indices.push_back(d); m.indices.push_back(c);
        }
    }
    FixWindingByNormals(m);
    return m;
}

inline MeshData GenerateCylinder(float radius = 1.0f, float height = 2.0f, int segments = 24) {
    MeshData m;
    const float PI = 3.14159265358979323846f;
    float halfH = height * 0.5f;

    // Side
    for (int i = 0; i <= segments; ++i) {
        float theta = 2.0f * PI * (float)i / (float)segments;
        float x = cosf(theta), z = sinf(theta);
        glm::vec3 n(x, 0, z);
        float u = (float)i / (float)segments;
        m.vertices.push_back({ { x * radius,  halfH, z * radius }, n,{ 0.7f,0.7f,0.7f },{ u, 0 } });
        m.vertices.push_back({ { x * radius, -halfH, z * radius }, n,{ 0.7f,0.7f,0.7f },{ u, 1 } });
    }
    for (int i = 0; i < segments; ++i) {
        uint32_t t0 = (uint32_t)(i * 2);
        uint32_t b0 = t0 + 1;
        uint32_t t1 = (uint32_t)((i + 1) * 2);
        uint32_t b1 = t1 + 1;
        m.indices.push_back(t0); m.indices.push_back(b0); m.indices.push_back(t1);
        m.indices.push_back(b0); m.indices.push_back(b1); m.indices.push_back(t1);
    }
    // Top cap
    uint32_t topC = (uint32_t)m.vertices.size();
    m.vertices.push_back({ { 0, halfH, 0 },{ 0, 1, 0 },{ 0.7f,0.7f,0.7f },{ 0.5f, 0.5f } });
    uint32_t topR = (uint32_t)m.vertices.size();
    for (int i = 0; i <= segments; ++i) {
        float theta = 2.0f * PI * (float)i / (float)segments;
        float x = cosf(theta), z = sinf(theta);
        m.vertices.push_back({ { x * radius, halfH, z * radius },{ 0, 1, 0 },{ 0.7f,0.7f,0.7f },{ x * 0.5f + 0.5f, z * 0.5f + 0.5f } });
    }
    for (int i = 0; i < segments; ++i) {
        m.indices.push_back(topC);
        m.indices.push_back(topR + i);
        m.indices.push_back(topR + i + 1);
    }
    // Bottom cap
    uint32_t botC = (uint32_t)m.vertices.size();
    m.vertices.push_back({ { 0, -halfH, 0 },{ 0,-1, 0 },{ 0.7f,0.7f,0.7f },{ 0.5f, 0.5f } });
    uint32_t botR = (uint32_t)m.vertices.size();
    for (int i = 0; i <= segments; ++i) {
        float theta = 2.0f * PI * (float)i / (float)segments;
        float x = cosf(theta), z = sinf(theta);
        m.vertices.push_back({ { x * radius, -halfH, z * radius },{ 0,-1, 0 },{ 0.7f,0.7f,0.7f },{ x * 0.5f + 0.5f, z * 0.5f + 0.5f } });
    }
    for (int i = 0; i < segments; ++i) {
        m.indices.push_back(botC);
        m.indices.push_back(botR + i + 1);
        m.indices.push_back(botR + i);
    }
    FixWindingByNormals(m);
    return m;
}

inline MeshData GenerateCapsule(float radius = 0.6f, float totalHeight = 2.0f, int rings = 8, int sectors = 24) {
    MeshData m;
    const float PI = 3.14159265358979323846f;
    float cylH = totalHeight - 2.0f * radius;
    if (cylH < 0.0f) cylH = 0.0f;
    float halfCyl = cylH * 0.5f;
    int ringCount = sectors + 1;

    // Upper hemisphere
    for (int r = 0; r <= rings; ++r) {
        float phi = (PI * 0.5f) * (float)r / (float)rings;
        float sp = sinf(phi), cp = cosf(phi);
        for (int s = 0; s <= sectors; ++s) {
            float theta = 2.0f * PI * (float)s / (float)sectors;
            glm::vec3 n(sp * cosf(theta), cp, sp * sinf(theta));
            glm::vec3 p = n * radius + glm::vec3(0.0f, halfCyl, 0.0f);
            float u = (float)s / (float)sectors;
            float v = (float)r / (float)rings * 0.25f;
            m.vertices.push_back({ p, n,{ 0.7f,0.7f,0.7f },{ u, v } });
        }
    }
    // Lower hemisphere
    for (int r = 0; r <= rings; ++r) {
        float phi = PI * 0.5f + (PI * 0.5f) * (float)r / (float)rings;
        float sp = sinf(phi), cp = cosf(phi);
        for (int s = 0; s <= sectors; ++s) {
            float theta = 2.0f * PI * (float)s / (float)sectors;
            glm::vec3 n(sp * cosf(theta), cp, sp * sinf(theta));
            glm::vec3 p = n * radius + glm::vec3(0.0f, -halfCyl, 0.0f);
            float u = (float)s / (float)sectors;
            float v = 0.75f + (float)r / (float)rings * 0.25f;
            m.vertices.push_back({ p, n,{ 0.7f,0.7f,0.7f },{ u, v } });
        }
    }
    int topRows = rings + 1;
    for (int r = 0; r < rings; ++r) {
        for (int s = 0; s < sectors; ++s) {
            uint32_t a = (uint32_t)(r * ringCount + s);
            uint32_t b = a + 1;
            uint32_t c = a + (uint32_t)ringCount;
            uint32_t d = c + 1;
            m.indices.push_back(a); m.indices.push_back(b); m.indices.push_back(c);
            m.indices.push_back(b); m.indices.push_back(d); m.indices.push_back(c);
        }
    }
    uint32_t baseBottom = (uint32_t)(topRows * ringCount);
    for (int r = 0; r < rings; ++r) {
        for (int s = 0; s < sectors; ++s) {
            uint32_t a = baseBottom + (uint32_t)(r * ringCount + s);
            uint32_t b = a + 1;
            uint32_t c = a + (uint32_t)ringCount;
            uint32_t d = c + 1;
            m.indices.push_back(a); m.indices.push_back(b); m.indices.push_back(c);
            m.indices.push_back(b); m.indices.push_back(d); m.indices.push_back(c);
        }
    }
    if (cylH > 0.001f) {
        uint32_t baseCyl = (uint32_t)m.vertices.size();
        for (int i = 0; i <= sectors; ++i) {
            float theta = 2.0f * PI * (float)i / (float)sectors;
            float x = cosf(theta), z = sinf(theta);
            glm::vec3 n(x, 0, z);
            float u = (float)i / (float)sectors;
            m.vertices.push_back({ { x * radius,  halfCyl, z * radius }, n,{ 0.7f,0.7f,0.7f },{ u, 0.25f } });
            m.vertices.push_back({ { x * radius, -halfCyl, z * radius }, n,{ 0.7f,0.7f,0.7f },{ u, 0.75f } });
        }
        for (int i = 0; i < sectors; ++i) {
            uint32_t t0 = baseCyl + (uint32_t)(i * 2);
            uint32_t b0 = t0 + 1;
            uint32_t t1 = t0 + 2;
            uint32_t b1 = t1 + 1;
            m.indices.push_back(t0); m.indices.push_back(b0); m.indices.push_back(t1);
            m.indices.push_back(b0); m.indices.push_back(b1); m.indices.push_back(t1);
        }
    }
    FixWindingByNormals(m);
    return m;
}

inline MeshData GenerateCone(float radius = 1.0f, float height = 2.0f, int segments = 24) {
    MeshData m;
    const float PI = 3.14159265358979323846f;
    float halfH = height * 0.5f;

    uint32_t apexIdx = 0;
    m.vertices.push_back({ { 0, halfH, 0 },{ 0, 1, 0 },{ 0.7f,0.7f,0.7f },{ 0.5f, 0 } });
    for (int i = 0; i <= segments; ++i) {
        float theta = 2.0f * PI * (float)i / (float)segments;
        float x = cosf(theta), z = sinf(theta);
        glm::vec3 n = glm::normalize(glm::vec3(x * height, radius, z * height));
        float u = (float)i / (float)segments;
        m.vertices.push_back({ { x * radius, -halfH, z * radius }, n,{ 0.7f,0.7f,0.7f },{ u, 1 } });
    }
    for (int i = 0; i < segments; ++i) {
        m.indices.push_back(apexIdx);
        m.indices.push_back(1 + i);
        m.indices.push_back(1 + i + 1);
    }
    // Bottom cap
    uint32_t botC = (uint32_t)m.vertices.size();
    m.vertices.push_back({ { 0, -halfH, 0 },{ 0,-1,0 },{ 0.7f,0.7f,0.7f },{ 0.5f, 0.5f } });
    uint32_t botR = (uint32_t)m.vertices.size();
    for (int i = 0; i <= segments; ++i) {
        float theta = 2.0f * PI * (float)i / (float)segments;
        float x = cosf(theta), z = sinf(theta);
        m.vertices.push_back({ { x * radius, -halfH, z * radius },{ 0,-1,0 },{ 0.7f,0.7f,0.7f },{ x * 0.5f + 0.5f, z * 0.5f + 0.5f } });
    }
    for (int i = 0; i < segments; ++i) {
        m.indices.push_back(botC);
        m.indices.push_back(botR + i + 1);
        m.indices.push_back(botR + i);
    }
    FixWindingByNormals(m);
    return m;
}

inline MeshData GeneratePlane(float size = 2.0f) {
    MeshData m;
    float h = size * 0.5f;
    m.vertices = {
        { { -h, 0,  h },{ 0,1,0 },{ 0.7f,0.7f,0.7f },{ 0, 1 } },
        { { h, 0,  h },{ 0,1,0 },{ 0.7f,0.7f,0.7f },{ 1, 1 } },
        { { h, 0, -h },{ 0,1,0 },{ 0.7f,0.7f,0.7f },{ 1, 0 } },
        { { -h, 0, -h },{ 0,1,0 },{ 0.7f,0.7f,0.7f },{ 0, 0 } }
    };
    m.indices = { 0,1,2, 0,2,3 };
    FixWindingByNormals(m);
    return m;
}

inline MeshData GenerateFloor(float halfSize = 20.0f) {
    MeshData m;
    m.vertices = {
        { { -halfSize, 0, -halfSize },{ 0,1,0 },{ 0.8f,0.8f,0.8f },{ 0, 0 } },
        { { halfSize, 0, -halfSize },{ 0,1,0 },{ 0.8f,0.8f,0.8f },{ 1, 0 } },
        { { halfSize, 0,  halfSize },{ 0,1,0 },{ 0.8f,0.8f,0.8f },{ 1, 1 } },
        { { -halfSize, 0,  halfSize },{ 0,1,0 },{ 0.8f,0.8f,0.8f },{ 0, 1 } }
    };
    m.indices = { 0,1,2, 0,2,3 };
    FixWindingByNormals(m);
    return m;
}