#pragma once
#include <glm/glm.hpp>
#include <vector>
#include <cstdint>
#include <cstring>
#include <algorithm>

struct Vertex {
    glm::vec3 pos;
    glm::vec3 normal;
    glm::vec3 color;
    glm::vec2 uv;
};

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
};

inline void FixWindingByNormals(MeshData& m) {
    for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
        Vertex& v0 = m.vertices[m.indices[i]];
        Vertex& v1 = m.vertices[m.indices[i + 1]];
        Vertex& v2 = m.vertices[m.indices[i + 2]];

        glm::vec3 faceN = glm::cross(v1.pos - v0.pos, v2.pos - v0.pos);
        glm::vec3 avgN = glm::normalize(v0.normal + v1.normal + v2.normal);

        if (glm::dot(faceN, avgN) > 0.0f) {
            std::swap(m.indices[i + 1], m.indices[i + 2]);
        }
    }
}

// ============================================================
// .fmesh — сырой бинарный формат модели
// Layout:
//   [magic "FMESH" 5 байт]
//   [version uint32 = 1]
//   [vertexCount uint32]
//   [indexCount uint32]
//   [vertexFormat uint32 = 1 (pos+normal+color+uv)]
//   [Vertex[vertexCount]]
//   [uint32_t[indexCount]]
// ============================================================

#pragma pack(push, 1)
struct FMeshHeader {
    char     magic[5];
    uint32_t version;
    uint32_t vertexCount;
    uint32_t indexCount;
    uint32_t vertexFormat;
};
#pragma pack(pop)

inline bool LoadFMeshFromMemory(const uint8_t* data, size_t size, MeshData& out) {
    if (!data || size < sizeof(FMeshHeader)) return false;

    FMeshHeader hdr;
    std::memcpy(&hdr, data, sizeof(hdr));

    if (std::memcmp(hdr.magic, "FMESH", 5) != 0) return false;
    if (hdr.version != 1) return false;
    if (hdr.vertexFormat != 1) return false;

    const size_t expectedSize =
        sizeof(FMeshHeader)
        + (size_t)hdr.vertexCount * sizeof(Vertex)
        + (size_t)hdr.indexCount * sizeof(uint32_t);
    if (size < expectedSize) return false;

    out.vertices.resize(hdr.vertexCount);
    out.indices.resize(hdr.indexCount);

    const uint8_t* p = data + sizeof(FMeshHeader);
    if (hdr.vertexCount > 0) {
        std::memcpy(out.vertices.data(), p, (size_t)hdr.vertexCount * sizeof(Vertex));
        p += (size_t)hdr.vertexCount * sizeof(Vertex);
    }
    if (hdr.indexCount > 0) {
        std::memcpy(out.indices.data(), p, (size_t)hdr.indexCount * sizeof(uint32_t));
    }
    return true;
}