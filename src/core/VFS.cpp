#include "core/VFS.h"
#include "core/Logger.h"
#include "core/Config.h"
#include "core/CVar.h"

#include "lz4.h"

#include <exception>
#include <fstream>
#include <filesystem>
#include <cstring>
#include <algorithm>
#include <cctype>
#include <limits>
#include <chrono>

// ============================================================
// ChaCha20 (минимальная реализация, public-domain-style)
// ============================================================
namespace {

    inline uint32_t rotl32(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

    inline void chacha_qr(uint32_t& a, uint32_t& b, uint32_t& c, uint32_t& d) {
        a += b; d ^= a; d = rotl32(d, 16);
        c += d; b ^= c; b = rotl32(b, 12);
        a += b; d ^= a; d = rotl32(d, 8);
        c += d; b ^= c; b = rotl32(b, 7);
    }

    void chacha20_block(const uint32_t key[8], uint32_t counter, const uint32_t nonce[3], uint32_t out[16]) {
        uint32_t state[16] = {
            0x61707865, 0x3320646e, 0x79622d32, 0x6b206574,
            key[0], key[1], key[2], key[3],
            key[4], key[5], key[6], key[7],
            counter, nonce[0], nonce[1], nonce[2]
        };
        uint32_t x[16];
        std::memcpy(x, state, sizeof(x));
        for (int i = 0; i < 10; ++i) {
            chacha_qr(x[0], x[4], x[8], x[12]);
            chacha_qr(x[1], x[5], x[9], x[13]);
            chacha_qr(x[2], x[6], x[10], x[14]);
            chacha_qr(x[3], x[7], x[11], x[15]);
            chacha_qr(x[0], x[5], x[10], x[15]);
            chacha_qr(x[1], x[6], x[11], x[12]);
            chacha_qr(x[2], x[7], x[8], x[13]);
            chacha_qr(x[3], x[4], x[9], x[14]);
        }
        for (int i = 0; i < 16; ++i) out[i] = x[i] + state[i];
    }

    void chacha20_crypt(const uint8_t key[32], const uint8_t nonce[12],
        uint32_t counter, const uint8_t* in, uint8_t* out, size_t len)
    {
        uint32_t keyW[8], nonceW[3];
        std::memcpy(keyW, key, 32);
        std::memcpy(nonceW, nonce, 12);
        size_t pos = 0;
        while (pos < len) {
            uint32_t block[16];
            chacha20_block(keyW, counter++, nonceW, block);
            const uint8_t* ks = reinterpret_cast<const uint8_t*>(block);
            for (size_t i = 0; i < 64 && pos < len; ++i, ++pos) {
                out[pos] = in[pos] ^ ks[i];
            }
        }
    }

    // ============================================================
    // Формат .glfut
    // ============================================================
    const uint8_t HEADER_XOR_KEY[32] = {
        0x5A, 0xA5, 0x13, 0x37, 0xC0, 0xDE, 0x77, 0x11,
        0x42, 0x99, 0xFA, 0xCE, 0xBE, 0xEF, 0x55, 0xAA,
        0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF,
        0xFE, 0xDC, 0xBA, 0x98, 0x76, 0x54, 0x32, 0x10
    };

    const uint8_t FILE_CHACHA_KEY[32] = {
        0xF0, 0xE1, 0xD2, 0xC3, 0xB4, 0xA5, 0x96, 0x87,
        0x78, 0x69, 0x5A, 0x4B, 0x3C, 0x2D, 0x1E, 0x0F,
        0xFF, 0xEE, 0xDD, 0xCC, 0xBB, 0xAA, 0x99, 0x88,
        0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0x00
    };

    const char     GLFUT_MAGIC[4] = { 'G','L','F','U' };
    const uint32_t GLFUT_VERSION = 1;
    const uint32_t GLFUT_FLAG_COMPRESSED = 1u;
    const uint32_t GLFUT_FLAG_ENCRYPTED = 2u;

#pragma pack(push, 1)
    struct GlfutHeader {
        char     magic[4];
        uint32_t version;
        uint32_t flags;
        uint32_t fileCount;
        uint32_t reserved;
        uint64_t tableOffset;
        uint64_t dataOffset;
        uint64_t fileSize;
        uint8_t  pad[4];
    };
    static_assert(sizeof(GlfutHeader) == 48, "GlfutHeader size must be 48");

    struct GlfutEntry {
        uint16_t nameLen;
        uint16_t reserved;
        uint32_t storedSize;
        uint32_t originalSize;
        uint64_t offset;
    };
    static_assert(sizeof(GlfutEntry) == 20, "GlfutEntry size must be 20");
#pragma pack(pop)

    void xorBlock(uint8_t* data, size_t len, size_t startOffset = 0) {
        for (size_t i = 0; i < len; ++i) {
            data[i] ^= HEADER_XOR_KEY[(startOffset + i) % 32];
        }
    }

    std::string ToLower(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        return s;
    }

    void VfsTrace(const std::string& msg) {
        std::ofstream f(
            EngineConfig::GetExeDir() / "vfs_trace.txt",
            std::ios::app
        );

        if (f.is_open()) {
            f << msg << '\n';
            f.flush();
        }
    }

    bool readFileFully(const std::filesystem::path& path, std::vector<uint8_t>& out) {
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if (!f.is_open()) return false;
        auto sz = f.tellg();
        if (sz < 0) return false;
        f.seekg(0);
        out.resize((size_t)sz);
        if (sz > 0) {
            f.read(reinterpret_cast<char*>(out.data()), sz);
            if (!f.good()) return false;
        }
        return true;
    }

}  // namespace

// ============================================================
// VFS
// ============================================================

VFS& VFS::Get() {
    static VFS inst;
    return inst;
}

bool VFS::Init() {
    VfsTrace("VFS Init: entered");

    if (m_Initialized) return true;

    int mode = 1;
    if (auto* cv = CVarRegistry::Get().Find("res_PackMode"))
        mode = cv->iValue;

    m_PackMode = std::clamp(mode, 0, 2);

    m_Entries.clear();
    m_PackFiles.clear();

    VfsTrace("VFS Init: before ScanPackFolder");

    if (m_PackMode >= 1)
        ScanPackFolder();

    VfsTrace("VFS Init: after ScanPackFolder");
    VfsTrace("VFS Init: before ScanResourceFolder");

    if (m_PackMode <= 1)
        ScanResourceFolder();

    VfsTrace("VFS Init: after ScanResourceFolder");

    m_Initialized = true;

    FROS_LOG_INFO("VFS initialized: mode=%d, packs=%zu, files=%zu",
        m_PackMode, m_PackFiles.size(), m_Entries.size());

    VfsTrace("VFS Init: completed");

    return true;
}

void VFS::Shutdown() {
    m_Entries.clear();
    m_PackFiles.clear();
    m_Initialized = false;
}

void VFS::Reload() {
    Shutdown();
    Init();
}

void VFS::ScanPackFolder() {
    namespace fs = std::filesystem;
    std::error_code ec;

    VfsTrace("ScanPackFolder: entered");

    auto root = EngineConfig::GetEngineRoot();

    VfsTrace("ScanPackFolder: engine root resolved");

    std::vector<fs::path> roots = {
        root / "GameSDK",
        root,
        EngineConfig::GetExeDir()
    };

    for (size_t rootIndex = 0; rootIndex < roots.size(); ++rootIndex) {
        const auto& dir = roots[rootIndex];

        VfsTrace(
            "Checking root[" + std::to_string(rootIndex) + "]: " +
            EngineConfig::PathToUtf8(dir)
        );

        if (!fs::exists(dir, ec) || ec) {
            ec.clear();
            VfsTrace("Root does not exist or cannot be accessed");
            continue;
        }

        VfsTrace("Root exists; before directory iteration");

        size_t entryIndex = 0;

        for (auto& entry : fs::directory_iterator(dir, ec)) {
            if (ec) {
                ec.clear();
                continue;
            }

            ++entryIndex;

            std::string path = EngineConfig::PathToUtf8(entry.path());

            VfsTrace(
                "Entry " + std::to_string(entryIndex) +
                ": before is_regular_file: " + path
            );

            std::error_code fec;

            if (!entry.is_regular_file(fec) || fec) {
                VfsTrace("Entry is not a regular file");
                continue;
            }

            VfsTrace("Entry is a regular file");

            auto ext = ToLower(entry.path().extension().string());

            if (ext != ".glfut")
                continue;

            VfsTrace("Found GLFUT: " + path);
            VfsTrace("Before LoadPack call");

            bool loaded = LoadPack(entry.path());

            VfsTrace(
                loaded
                ? "After LoadPack: success"
                : "After LoadPack: failed"
            );

            if (loaded) {
                m_PackFiles.push_back(entry.path());
            }
        }

        VfsTrace("Root scan completed");
    }

    VfsTrace("ScanPackFolder: completed");
}

bool VFS::LoadPack(const std::filesystem::path& glfutPath) {
    const std::string pathForLog = EngineConfig::PathToUtf8(glfutPath);

    VfsTrace("LoadPack: entered");
    try {
        namespace fs = std::filesystem;

        constexpr uint32_t MAX_GLFUT_FILES = 1'000'000;
        constexpr uint16_t MAX_GLFUT_NAME_LENGTH = 1024;
        constexpr uint64_t MAX_GLFUT_NAMES_SIZE = 256ull * 1024 * 1024;

        std::error_code ec;

        // ----------------------------------------------------
        // 1. Проверяем размер файла
        // ----------------------------------------------------

        uintmax_t rawSize = fs::file_size(glfutPath, ec);

        if (ec || rawSize < sizeof(GlfutHeader)) {
            FROS_LOG_WARN(
                "VFS: '%s' is too small or unreadable",
                pathForLog.c_str()
            );
            return false;
        }

        if (rawSize > static_cast<uintmax_t>(
            std::numeric_limits<std::streamoff>::max())) {

            FROS_LOG_WARN(
                "VFS: '%s' is too large",
                pathForLog.c_str()
            );
            return false;
        }

        const uint64_t actualFileSize = static_cast<uint64_t>(rawSize);

        std::ifstream f(glfutPath, std::ios::binary);

        if (!f.is_open()) {
            FROS_LOG_WARN(
                "VFS: cannot open '%s'",
                pathForLog.c_str()
            );
            return false;
        }

        // ----------------------------------------------------
        // 2. Читаем заголовок
        // ----------------------------------------------------

        GlfutHeader hdr{};

        f.read(
            reinterpret_cast<char*>(&hdr),
            sizeof(hdr)
        );

        if (f.gcount() != sizeof(hdr)) {
            FROS_LOG_WARN(
                "VFS: incomplete header in '%s'",
                pathForLog.c_str()
            );
            return false;
        }

        xorBlock(
            reinterpret_cast<uint8_t*>(&hdr),
            sizeof(hdr)
        );

        if (std::memcmp(hdr.magic, GLFUT_MAGIC, 4) != 0) {
            FROS_LOG_WARN(
                "VFS: bad magic in '%s'",
                pathForLog.c_str()
            );
            return false;
        }

        if (hdr.version != GLFUT_VERSION) {
            FROS_LOG_WARN(
                "VFS: unsupported version %u in '%s'",
                hdr.version,
                pathForLog.c_str()
            );
            return false;
        }

        if (hdr.reserved != 0) {
            FROS_LOG_WARN(
                "VFS: invalid reserved field in '%s'",
                pathForLog.c_str()
            );
            return false;
        }

        if (hdr.flags & ~(GLFUT_FLAG_COMPRESSED | GLFUT_FLAG_ENCRYPTED)) {
            FROS_LOG_WARN(
                "VFS: unknown flags in '%s'",
                pathForLog.c_str()
            );
            return false;
        }

        // Проверяем заявленный размер пакета.
        if (hdr.fileSize != actualFileSize) {
            FROS_LOG_WARN(
                "VFS: file size mismatch in '%s'",
                pathForLog.c_str()
            );
            return false;
        }

        if (hdr.fileSize < sizeof(GlfutHeader)) {
            return false;
        }

        // ----------------------------------------------------
        // 3. Проверяем таблицу файлов
        // ----------------------------------------------------

        if (hdr.fileCount > MAX_GLFUT_FILES) {
            FROS_LOG_WARN(
                "VFS: too many files in '%s': %u",
                pathForLog.c_str(),
                hdr.fileCount
            );
            return false;
        }

        if (hdr.tableOffset < sizeof(GlfutHeader)) {
            FROS_LOG_WARN(
                "VFS: invalid table offset in '%s'",
                pathForLog.c_str()
            );
            return false;
        }

        const uint64_t tableSize =
            static_cast<uint64_t>(hdr.fileCount) *
            sizeof(GlfutEntry);

        // Проверка диапазона без переполнения.
        auto rangeFits = [](uint64_t offset,
            uint64_t size,
            uint64_t total) -> bool {
                return offset <= total && size <= total - offset;
            };

        if (!rangeFits(
            hdr.tableOffset,
            tableSize,
            hdr.fileSize)) {

            FROS_LOG_WARN(
                "VFS: invalid table range in '%s'",
                pathForLog.c_str()
            );
            return false;
        }

        if (tableSize >
            static_cast<uint64_t>(
                std::numeric_limits<std::streamsize>::max())) {
            return false;
        }

        const uint64_t tableEnd =
            hdr.tableOffset + tableSize;

        if (hdr.dataOffset < tableEnd ||
            hdr.dataOffset > hdr.fileSize) {

            FROS_LOG_WARN(
                "VFS: invalid data offset in '%s'",
                pathForLog.c_str()
            );
            return false;
        }

        f.seekg(
            static_cast<std::streamoff>(hdr.tableOffset),
            std::ios::beg
        );

        if (!f) {
            return false;
        }

        std::vector<GlfutEntry> entries(hdr.fileCount);

        if (!entries.empty()) {
            f.read(
                reinterpret_cast<char*>(entries.data()),
                static_cast<std::streamsize>(tableSize)
            );

            if (f.gcount() != static_cast<std::streamsize>(tableSize)) {
                FROS_LOG_WARN(
                    "VFS: incomplete table in '%s'",
                    pathForLog.c_str()
                );
                return false;
            }

            xorBlock(
                reinterpret_cast<uint8_t*>(entries.data()),
                static_cast<size_t>(tableSize),
                sizeof(hdr)
            );
        }

        // ----------------------------------------------------
        // 4. Читаем и проверяем имена
        // ----------------------------------------------------

        std::vector<std::string> names;
        names.reserve(hdr.fileCount);

        uint64_t nameOffset = 0;

        const uint64_t availableNamesSize =
            hdr.dataOffset - tableEnd;

        if (availableNamesSize > MAX_GLFUT_NAMES_SIZE) {
            FROS_LOG_WARN(
                "VFS: name table too large in '%s'",
                pathForLog.c_str()
            );
            return false;
        }

        for (uint32_t i = 0; i < hdr.fileCount; ++i) {
            const uint16_t nameLen = entries[i].nameLen;

            if (nameLen == 0 ||
                nameLen > MAX_GLFUT_NAME_LENGTH) {

                FROS_LOG_WARN(
                    "VFS: invalid name length in '%s'",
                    pathForLog.c_str()
                );
                return false;
            }

            if (nameLen > availableNamesSize - nameOffset) {
                FROS_LOG_WARN(
                    "VFS: name table exceeds bounds in '%s'",
                    pathForLog.c_str()
                );
                return false;
            }

            std::string name(nameLen, '\0');

            f.read(
                &name[0],
                static_cast<std::streamsize>(nameLen)
            );

            if (f.gcount() != static_cast<std::streamsize>(nameLen)) {
                FROS_LOG_WARN(
                    "VFS: incomplete filename in '%s'",
                    pathForLog.c_str()
                );
                return false;
            }

            xorBlock(
                reinterpret_cast<uint8_t*>(&name[0]),
                nameLen,
                static_cast<size_t>(nameOffset)
            );

            nameOffset += nameLen;

            // Нормализуем разделители.
            std::replace(
                name.begin(),
                name.end(),
                '\\',
                '/'
            );

            // Запрещаем абсолютные и небезопасные пути.
            bool invalidPath =
                name.empty() ||
                name.front() == '/' ||
                name.find('\0') != std::string::npos;

            if (name.size() >= 2 &&
                std::isalpha(static_cast<unsigned char>(name[0])) &&
                name[1] == ':') {
                invalidPath = true;
            }

            size_t componentStart = 0;

            while (!invalidPath && componentStart <= name.size()) {
                size_t componentEnd = name.find('/', componentStart);

                if (componentEnd == std::string::npos)
                    componentEnd = name.size();

                std::string component = name.substr(
                    componentStart,
                    componentEnd - componentStart
                );

                if (component == ".." || component == ".") {
                    invalidPath = true;
                    break;
                }

                if (componentEnd == name.size())
                    break;

                componentStart = componentEnd + 1;
            }

            if (invalidPath) {
                FROS_LOG_WARN(
                    "VFS: invalid resource path in '%s'",
                    pathForLog.c_str()
                );
                return false;
            }

            names.push_back(std::move(name));
        }

        // Таблица имён должна заканчиваться точно на dataOffset.
        const std::streampos namesEndPos = f.tellg();

        if (namesEndPos == std::streampos(-1) ||
            static_cast<uint64_t>(
                static_cast<std::streamoff>(namesEndPos)
                ) != hdr.dataOffset) {

            FROS_LOG_WARN(
                "VFS: invalid name table size in '%s'",
                pathForLog.c_str()
            );
            return false;
        }

        // ----------------------------------------------------
        // 5. Проверяем расположение всех блоков данных
        // ----------------------------------------------------

        const bool compressed =
            (hdr.flags & GLFUT_FLAG_COMPRESSED) != 0;

        const bool encrypted =
            (hdr.flags & GLFUT_FLAG_ENCRYPTED) != 0;

        const uint64_t dataRegionSize =
            hdr.fileSize - hdr.dataOffset;

        std::vector<VFSFile> loadedFiles;
        loadedFiles.reserve(hdr.fileCount);

        for (uint32_t i = 0; i < hdr.fileCount; ++i) {
            const auto& entry = entries[i];

            // LZ4 принимает размеры типа int.
            if (entry.storedSize >
                static_cast<uint32_t>(
                    std::numeric_limits<int>::max()) ||
                entry.originalSize >
                static_cast<uint32_t>(
                    std::numeric_limits<int>::max())) {

                FROS_LOG_WARN(
                    "VFS: resource too large in '%s'",
                    pathForLog.c_str()
                );
                return false;
            }

            if (compressed && entry.storedSize < 4) {
                FROS_LOG_WARN(
                    "VFS: invalid compressed block in '%s'",
                    pathForLog.c_str()
                );
                return false;
            }

            if (!compressed &&
                entry.storedSize != entry.originalSize) {

                FROS_LOG_WARN(
                    "VFS: invalid uncompressed size in '%s'",
                    pathForLog.c_str()
                );
                return false;
            }

            const uint64_t blockSize =
                static_cast<uint64_t>(entry.storedSize) +
                (encrypted ? 12ull : 0ull);

            if (!rangeFits(
                entry.offset,
                blockSize,
                dataRegionSize)) {

                FROS_LOG_WARN(
                    "VFS: resource points outside pack in '%s'",
                    pathForLog.c_str()
                );
                return false;
            }

            VFSFile vf;

            vf.sourcePack = glfutPath;
            vf.offset = hdr.dataOffset + entry.offset;
            vf.storedSize = entry.storedSize;
            vf.originalSize = entry.originalSize;
            vf.compressed = compressed;
            vf.encrypted = encrypted;

            loadedFiles.push_back(std::move(vf));
        }

        // ----------------------------------------------------
        // 6. Все проверки прошли — регистрируем ресурсы
        // ----------------------------------------------------

        for (uint32_t i = 0; i < hdr.fileCount; ++i) {
            m_Entries[names[i]] = std::move(loadedFiles[i]);
        }

        FROS_LOG_INFO(
            "VFS: loaded pack '%s' (%u files)",
            pathForLog.c_str(),
            hdr.fileCount
        );

        return true;
    }
    catch (const std::exception& e) {
        FROS_LOG_WARN(
            "VFS: LoadPack('%s') failed: %s",
            pathForLog.c_str(),
            e.what()
        );

        return false;
    }
    catch (...) {
        FROS_LOG_WARN(
            "VFS: LoadPack('%s') failed (unknown error)",
            pathForLog.c_str()
        );

        return false;
    }
}

void VFS::ScanResourceFolder() {
    namespace fs = std::filesystem;
    std::error_code ec;
    auto root = EngineConfig::GetResourceDir();
    if (!fs::exists(root, ec) || ec) return;

    for (auto& entry : fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec)) {
        if (ec) { ec.clear(); continue; }
        try {
            std::error_code fec;
            if (!entry.is_regular_file(fec) || fec) continue;

            auto rel = fs::relative(entry.path(), root, fec);
            if (fec) continue;
            std::string relStr = rel.generic_string();

            // Уже есть из pack (mixed mode) — не перезаписываем
            if (m_Entries.count(relStr)) continue;

            VFSFile vf;
            vf.sourcePack = "";   // диск
            m_Entries[relStr] = vf;
        }
        catch (...) {}
    }
}

bool VFS::ReadBytes(const std::string& relPathIn, std::vector<uint8_t>& out) {
    std::string relPath = relPathIn;
    std::replace(relPath.begin(), relPath.end(), '\\', '/');

    // 1. В .glfut?
    auto it = m_Entries.find(relPath);
    if (it != m_Entries.end() && !it->second.sourcePack.empty()) {
        return ReadFromPack(it->second, out);
    }

    // 2. На диске в Resource/ (только если не strict-режим)
    if (m_PackMode <= 1) {
        namespace fs = std::filesystem;
        std::error_code ec;

        auto fullPath = EngineConfig::GetResourceDir() / relPath;
        if (fs::exists(fullPath, ec) && !ec) {
            return readFileFully(fullPath, out);
        }

        // 3. Как обычный путь на диске (сцены в Project/, абсолютные пути, cwd)
        if (fs::exists(relPath, ec) && !ec) {
            return readFileFully(relPath, out);
        }
        auto resolved = EngineConfig::ResolveConfigPath(relPath);
        if (!resolved.empty()) {
            return readFileFully(resolved, out);
        }
    }

    return false;
}

bool VFS::ReadFromPack(const VFSFile& vf, std::vector<uint8_t>& out) {
    // При любой ошибке результат должен быть пустым.
    out.clear();
    const std::string packPathForLog =
        EngineConfig::PathToUtf8(vf.sourcePack);

    try {
        namespace fs = std::filesystem;

        constexpr uint64_t NONCE_SIZE = 12;

        // ----------------------------------------------------
        // 1. Проверяем существование и размер пакета
        // ----------------------------------------------------

        std::error_code ec;
        uintmax_t rawSize = fs::file_size(vf.sourcePack, ec);

        if (ec) {
            FROS_LOG_WARN(
                "VFS: cannot get size of pack '%s'",
                packPathForLog.c_str()
            );
            return false;
        }

        const uint64_t packSize = static_cast<uint64_t>(rawSize);

        if (vf.offset > packSize) {
            FROS_LOG_WARN(
                "VFS: invalid resource offset in '%s'",
                packPathForLog.c_str()
            );
            return false;
        }

        // ----------------------------------------------------
        // 2. Проверяем размеры ресурса
        // ----------------------------------------------------

        if (vf.storedSize >
            static_cast<uint32_t>(
                std::numeric_limits<int>::max()) ||
            vf.originalSize >
            static_cast<uint32_t>(
                std::numeric_limits<int>::max())) {

            FROS_LOG_WARN(
                "VFS: resource size exceeds supported limits in '%s'",
                packPathForLog.c_str()
            );
            return false;
        }

        if (vf.compressed && vf.storedSize < 4) {
            FROS_LOG_WARN(
                "VFS: invalid compressed resource in '%s'",
                packPathForLog.c_str()
            );
            return false;
        }

        if (!vf.compressed &&
            vf.storedSize != vf.originalSize) {

            FROS_LOG_WARN(
                "VFS: stored/original size mismatch in '%s'",
                packPathForLog.c_str()
            );
            return false;
        }

        if (vf.offset >
            static_cast<uint64_t>(
                std::numeric_limits<std::streamoff>::max())) {

            FROS_LOG_WARN(
                "VFS: resource offset is too large in '%s'",
                packPathForLog.c_str()
            );
            return false;
        }

        // Проверяем, что nonce и данные находятся внутри пакета.
        const uint64_t nonceSize =
            vf.encrypted ? NONCE_SIZE : 0;

        const uint64_t availableSize =
            packSize - vf.offset;

        if (nonceSize > availableSize ||
            vf.storedSize > availableSize - nonceSize) {

            FROS_LOG_WARN(
                "VFS: resource exceeds pack boundaries in '%s'",
                packPathForLog.c_str()
            );
            return false;
        }

        // ----------------------------------------------------
        // 3. Открываем пакет и переходим к ресурсу
        // ----------------------------------------------------

        std::ifstream f(vf.sourcePack, std::ios::binary);

        if (!f.is_open()) {
            FROS_LOG_WARN(
                "VFS: cannot open pack '%s'",
                packPathForLog.c_str()
            );
            return false;
        }

        f.seekg(
            static_cast<std::streamoff>(vf.offset),
            std::ios::beg
        );

        if (!f) {
            FROS_LOG_WARN(
                "VFS: failed to seek resource in '%s'",
                packPathForLog.c_str()
            );
            return false;
        }

        // ----------------------------------------------------
        // 4. Читаем nonce и зашифрованные данные
        // ----------------------------------------------------

        uint8_t nonce[12] = {};

        if (vf.encrypted) {
            f.read(
                reinterpret_cast<char*>(nonce),
                sizeof(nonce)
            );

            if (f.gcount() != sizeof(nonce)) {
                FROS_LOG_WARN(
                    "VFS: incomplete nonce in '%s'",
                    packPathForLog.c_str()
                );
                return false;
            }
        }

        std::vector<uint8_t> stored(vf.storedSize);

        if (vf.storedSize > 0) {
            f.read(
                reinterpret_cast<char*>(stored.data()),
                static_cast<std::streamsize>(vf.storedSize)
            );

            if (f.gcount() !=
                static_cast<std::streamsize>(vf.storedSize)) {

                FROS_LOG_WARN(
                    "VFS: incomplete resource data in '%s'",
                    packPathForLog.c_str()
                );
                return false;
            }
        }

        // ----------------------------------------------------
        // 5. Расшифровываем ChaCha20
        // ----------------------------------------------------

        if (vf.encrypted && !stored.empty()) {
            std::vector<uint8_t> decrypted(stored.size());

            chacha20_crypt(
                FILE_CHACHA_KEY,
                nonce,
                1,
                stored.data(),
                decrypted.data(),
                stored.size()
            );

            stored.swap(decrypted);
        }

        // ----------------------------------------------------
        // 6. Распаковываем LZ4
        // ----------------------------------------------------

        if (vf.compressed) {
            if (stored.size() < 4) {
                FROS_LOG_WARN(
                    "VFS: compressed data is too small in '%s'",
                    packPathForLog.c_str()
                );
                return false;
            }

            uint32_t uncompressedSize = 0;

            std::memcpy(
                &uncompressedSize,
                stored.data(),
                sizeof(uncompressedSize)
            );

            // Размер внутри LZ4-блока обязан совпадать
            // с размером из таблицы .glfut.
            if (uncompressedSize != vf.originalSize) {
                FROS_LOG_WARN(
                    "VFS: decompressed size mismatch in '%s'",
                    packPathForLog.c_str()
                );
                return false;
            }

            const size_t compressedSize = stored.size() - 4;

            if (compressedSize >
                static_cast<size_t>(
                    std::numeric_limits<int>::max())) {

                FROS_LOG_WARN(
                    "VFS: compressed block is too large in '%s'",
                    packPathForLog.c_str()
                );
                return false;
            }

            std::vector<uint8_t> decompressed(uncompressedSize);

            // Для пустого файла используем временный адрес,
            // чтобы не передавать nullptr в LZ4.
            uint8_t emptyDestination = 0;

            char* destination = decompressed.empty()
                ? reinterpret_cast<char*>(&emptyDestination)
                : reinterpret_cast<char*>(decompressed.data());

            int decoded = LZ4_decompress_safe(
                reinterpret_cast<const char*>(stored.data() + 4),
                destination,
                static_cast<int>(compressedSize),
                static_cast<int>(uncompressedSize)
            );

            if (decoded < 0 ||
                static_cast<uint32_t>(decoded) != uncompressedSize) {

                FROS_LOG_WARN(
                    "VFS: LZ4 decompression failed for '%s'",
                    packPathForLog.c_str()
                );
                return false;
            }

            out = std::move(decompressed);

            return true;
        }

        // ----------------------------------------------------
        // 7. Если сжатия нет — отдаём исходные данные
        // ----------------------------------------------------

        out = std::move(stored);

        return true;
    }
    catch (const std::exception& e) {
        out.clear();

        FROS_LOG_WARN(
            "VFS: ReadFromPack('%s') failed: %s",
            packPathForLog.c_str(),
            e.what()
        );

        return false;
    }
    catch (...) {
        out.clear();

        FROS_LOG_WARN(
            "VFS: ReadFromPack('%s') failed (unknown error)",
            packPathForLog.c_str()
        );

        return false;
    }
}

bool VFS::ReadText(const std::string& relPath, std::string& out) {
    std::vector<uint8_t> bytes;
    if (!ReadBytes(relPath, bytes)) return false;
    out.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return true;
}

bool VFS::Exists(const std::string& relPathIn) const {
    std::string relPath = relPathIn;
    std::replace(relPath.begin(), relPath.end(), '\\', '/');

    if (m_Entries.count(relPath)) return true;

    if (m_PackMode <= 1) {
        namespace fs = std::filesystem;
        std::error_code ec;
        auto fullPath = EngineConfig::GetResourceDir() / relPath;
        if (fs::exists(fullPath, ec) && !ec) return true;
    }
    return false;
}

std::vector<std::string> VFS::ListFiles(const std::string& prefix) const {
    std::vector<std::string> result;
    for (const auto& kv : m_Entries) {
        if (!prefix.empty() && kv.first.rfind(prefix, 0) != 0) continue;
        result.push_back(kv.first);
    }
    std::sort(result.begin(), result.end());
    return result;
}

std::string VFS::ResolvePathOnDisk(const std::string& relPath) const {
    namespace fs = std::filesystem;
    std::error_code ec;
    auto fullPath = EngineConfig::GetResourceDir() / relPath;
    if (fs::exists(fullPath, ec) && !ec) return fullPath.string();

    auto cfg = EngineConfig::ResolveConfigPath(relPath);
    if (!cfg.empty()) return cfg.string();

    return "";
}

// ============================================================
// Упаковка
// ============================================================
bool VFS::PackFolder(
    const std::string& folder,
    const std::string& outputPath,
    bool compress,
    bool encrypt)
{
    namespace fs = std::filesystem;

    constexpr uint32_t MAX_GLFUT_FILES = 1'000'000;
    constexpr uint16_t MAX_GLFUT_NAME_LENGTH = 1024;
    constexpr uint64_t MAX_GLFUT_NAMES_SIZE = 256ull * 1024 * 1024;

    fs::path tempPath;
    fs::path backupPath;

    bool oldFileMoved = false;
    bool committed = false;

    try {
        // ----------------------------------------------------
        // 1. Проверяем директории
        // ----------------------------------------------------

        if (outputPath.empty()) {
            FROS_LOG_ERR("VFS::PackFolder: output path is empty");
            return false;
        }

        fs::path resDir = EngineConfig::GetResourceDir();
        fs::path relativeFolder = fs::u8path(folder);

        if (relativeFolder.is_absolute() || relativeFolder.has_root_name()) {
            FROS_LOG_ERR("VFS::PackFolder: folder must be relative to Resource/");
            return false;
        }

        for (const auto& part : relativeFolder) {
            if (part == "..") {
                FROS_LOG_ERR("VFS::PackFolder: parent traversal is not allowed");
                return false;
            }
        }

        fs::path scanRoot =
            (resDir / relativeFolder).lexically_normal();

        std::error_code ec;

        if (!fs::exists(scanRoot, ec) || ec ||
            !fs::is_directory(scanRoot, ec) || ec) {

            FROS_LOG_ERR(
                "VFS::PackFolder: '%s' does not exist or is not a directory",
                EngineConfig::PathToUtf8(scanRoot).c_str()
            );
            return false;
        }

        // ----------------------------------------------------
        // 2. Собираем список исходников
        // ----------------------------------------------------

        struct InputFile {
            std::string relPath;
            fs::path absPath;
        };

        std::vector<InputFile> inputs;

        fs::recursive_directory_iterator it(
            scanRoot,
            fs::directory_options::skip_permission_denied,
            ec
        );

        fs::recursive_directory_iterator end;

        if (ec) {
            FROS_LOG_ERR(
                "VFS::PackFolder: cannot scan directory: %s",
                ec.message().c_str()
            );
            return false;
        }

        while (it != end) {
            const fs::directory_entry& entry = *it;

            std::error_code fec;

            bool isSymlink = entry.is_symlink(fec);

            if (fec) {
                FROS_LOG_ERR(
                    "VFS::PackFolder: cannot inspect '%s'",
                    EngineConfig::PathToUtf8(entry.path()).c_str()
                );
                return false;
            }

            // Не включаем символические ссылки.
            if (!isSymlink) {
                bool isRegular = entry.is_regular_file(fec);

                if (fec) {
                    FROS_LOG_ERR(
                        "VFS::PackFolder: cannot inspect file '%s'",
                        EngineConfig::PathToUtf8(entry.path()).c_str()
                    );
                    return false;
                }

                if (isRegular) {
                    if (inputs.size() >= MAX_GLFUT_FILES) {
                        FROS_LOG_ERR(
                            "VFS::PackFolder: too many files (maximum %u)",
                            MAX_GLFUT_FILES
                        );
                        return false;
                    }

                    fs::path rel =
                        entry.path().lexically_relative(resDir);

                    if (rel.empty() || rel.is_absolute() || rel.has_root_name()) {
                        FROS_LOG_ERR(
                            "VFS::PackFolder: invalid relative path"
                        );
                        return false;
                    }

                    InputFile in;

                    in.relPath = rel.generic_string();
                    std::replace(
                        in.relPath.begin(),
                        in.relPath.end(),
                        '\\',
                        '/'
                    );

                    if (in.relPath.empty() ||
                        in.relPath.size() > MAX_GLFUT_NAME_LENGTH) {

                        FROS_LOG_ERR(
                            "VFS::PackFolder: invalid filename length: '%s'",
                            in.relPath.c_str()
                        );
                        return false;
                    }

                    bool invalidPath = false;

                    for (const auto& component : fs::u8path(in.relPath)) {
                        if (component == "." || component == "..") {
                            invalidPath = true;
                            break;
                        }
                    }

                    if (invalidPath) {
                        FROS_LOG_ERR(
                            "VFS::PackFolder: unsafe path '%s'",
                            in.relPath.c_str()
                        );
                        return false;
                    }

                    in.absPath = entry.path();

                    inputs.push_back(std::move(in));
                }
            }

            it.increment(ec);

            if (ec) {
                FROS_LOG_ERR(
                    "VFS::PackFolder: directory iteration failed: %s",
                    ec.message().c_str()
                );
                return false;
            }
        }

        if (inputs.empty()) {
            FROS_LOG_ERR(
                "VFS::PackFolder: no files in '%s'",
                EngineConfig::PathToUtf8(scanRoot).c_str()
            );
            return false;
        }

        std::sort(
            inputs.begin(),
            inputs.end(),
            [](const InputFile& a, const InputFile& b) {
                return a.relPath < b.relPath;
            }
        );

        FROS_LOG_INFO(
            "VFS::PackFolder: preparing %zu files -> '%s' (compress=%d, encrypt=%d)",
            inputs.size(),
            outputPath.c_str(),
            (int)compress,
            (int)encrypt
        );

        // ----------------------------------------------------
        // 3. Готовим данные файлов
        // ----------------------------------------------------

        struct OutFile {
            std::string relPath;

            uint32_t storedSize = 0;
            uint32_t originalSize = 0;

            std::vector<uint8_t> data;

            uint8_t nonce[12] = {};
        };

        std::vector<OutFile> outFiles;
        outFiles.reserve(inputs.size());

        uint64_t nonceCounter = 0x123456789ABCDEF0ULL;
        uint64_t namesSize = 0;

        static const char emptySource = '\0';

        for (const auto& in : inputs) {
            // Проверяем размер до чтения.
            uintmax_t inputSize = fs::file_size(in.absPath, ec);

            if (ec) {
                FROS_LOG_ERR(
                    "VFS::PackFolder: cannot get size of '%s': %s",
                    in.relPath.c_str(),
                    ec.message().c_str()
                );
                return false;
            }

            // ReadFromPack использует LZ4 и int-размеры.
            if (inputSize >
                static_cast<uintmax_t>(
                    std::numeric_limits<int>::max())) {

                FROS_LOG_ERR(
                    "VFS::PackFolder: file exceeds supported size: '%s'",
                    in.relPath.c_str()
                );
                return false;
            }

            if (inputSize >
                std::numeric_limits<uint32_t>::max()) {

                FROS_LOG_ERR(
                    "VFS::PackFolder: file exceeds format limit: '%s'",
                    in.relPath.c_str()
                );
                return false;
            }

            std::vector<uint8_t> original;

            if (!readFileFully(in.absPath, original)) {
                FROS_LOG_ERR(
                    "VFS::PackFolder: failed to read '%s'",
                    in.relPath.c_str()
                );
                return false;
            }

            if (original.size() != inputSize) {
                FROS_LOG_ERR(
                    "VFS::PackFolder: file changed during reading: '%s'",
                    in.relPath.c_str()
                );
                return false;
            }

            OutFile of;

            of.relPath = in.relPath;
            of.originalSize = static_cast<uint32_t>(original.size());

            // ------------------------------------------------
            // Сжатие
            // ------------------------------------------------

            if (compress) {
                int srcSize = static_cast<int>(original.size());

                int maxDstSize = LZ4_compressBound(srcSize);

                if (maxDstSize <= 0) {
                    FROS_LOG_ERR(
                        "VFS::PackFolder: invalid LZ4 input size: '%s'",
                        in.relPath.c_str()
                    );
                    return false;
                }

                std::vector<uint8_t> compressed(
                    static_cast<size_t>(maxDstSize) + sizeof(uint32_t)
                );

                // Первые 4 байта — исходный размер.
                std::memcpy(
                    compressed.data(),
                    &of.originalSize,
                    sizeof(of.originalSize)
                );

                const char* source = original.empty()
                    ? &emptySource
                    : reinterpret_cast<const char*>(original.data());

                int encoded = LZ4_compress_default(
                    source,
                    reinterpret_cast<char*>(
                        compressed.data() + sizeof(uint32_t)
                        ),
                    srcSize,
                    maxDstSize
                );

                if (encoded <= 0) {
                    FROS_LOG_ERR(
                        "VFS::PackFolder: LZ4 compression failed for '%s'",
                        in.relPath.c_str()
                    );
                    return false;
                }

                compressed.resize(
                    sizeof(uint32_t) + static_cast<size_t>(encoded)
                );

                of.data = std::move(compressed);
            }
            else {
                of.data = std::move(original);
            }

            if (of.data.size() >
                std::numeric_limits<uint32_t>::max()) {

                FROS_LOG_ERR(
                    "VFS::PackFolder: stored file is too large: '%s'",
                    in.relPath.c_str()
                );
                return false;
            }

            of.storedSize = static_cast<uint32_t>(of.data.size());

            // ------------------------------------------------
            // Шифрование
            // ------------------------------------------------

            if (encrypt) {
                uint64_t v = nonceCounter++;

                std::memcpy(of.nonce, &v, sizeof(v));
                std::memset(of.nonce + sizeof(v), 0, 4);

                if (!of.data.empty()) {
                    std::vector<uint8_t> encryptedData(of.data.size());

                    chacha20_crypt(
                        FILE_CHACHA_KEY,
                        of.nonce,
                        1,
                        of.data.data(),
                        encryptedData.data(),
                        of.data.size()
                    );

                    of.data.swap(encryptedData);
                }
            }

            if (namesSize >
                MAX_GLFUT_NAMES_SIZE - of.relPath.size()) {

                FROS_LOG_ERR(
                    "VFS::PackFolder: name table exceeds maximum size"
                );
                return false;
            }

            namesSize += of.relPath.size();

            outFiles.push_back(std::move(of));
        }

        if (outFiles.empty()) {
            FROS_LOG_ERR(
                "VFS::PackFolder: no files successfully prepared"
            );
            return false;
        }

        // ----------------------------------------------------
        // 4. Рассчитываем таблицу и смещения
        // ----------------------------------------------------

        auto checkedAdd = [](
            uint64_t a,
            uint64_t b,
            uint64_t& result) -> bool {

                if (b > std::numeric_limits<uint64_t>::max() - a)
                    return false;

                result = a + b;
                return true;
            };

        const uint64_t tableOffset = sizeof(GlfutHeader);

        const uint64_t tableSize =
            static_cast<uint64_t>(outFiles.size()) *
            sizeof(GlfutEntry);

        uint64_t tableEnd = 0;

        if (!checkedAdd(tableOffset, tableSize, tableEnd)) {
            FROS_LOG_ERR("VFS::PackFolder: table size overflow");
            return false;
        }

        uint64_t dataOffset = 0;

        if (!checkedAdd(tableEnd, namesSize, dataOffset)) {
            FROS_LOG_ERR("VFS::PackFolder: data offset overflow");
            return false;
        }

        std::vector<uint64_t> dataOffsets(outFiles.size());

        uint64_t totalDataSize = 0;

        for (size_t i = 0; i < outFiles.size(); ++i) {
            dataOffsets[i] = totalDataSize;

            uint64_t blockSize = outFiles[i].data.size();

            if (encrypt &&
                !checkedAdd(blockSize, 12, blockSize)) {

                FROS_LOG_ERR("VFS::PackFolder: encrypted block overflow");
                return false;
            }

            if (!checkedAdd(totalDataSize, blockSize, totalDataSize)) {
                FROS_LOG_ERR("VFS::PackFolder: total data size overflow");
                return false;
            }
        }

        uint64_t fileSize = 0;

        if (!checkedAdd(dataOffset, totalDataSize, fileSize)) {
            FROS_LOG_ERR("VFS::PackFolder: final size overflow");
            return false;
        }

        if (fileSize >
            static_cast<uint64_t>(
                std::numeric_limits<std::streamoff>::max()) ||
            fileSize >
            static_cast<uint64_t>(
                std::numeric_limits<std::streamsize>::max())) {

            FROS_LOG_ERR(
                "VFS::PackFolder: output exceeds supported file size"
            );
            return false;
        }

        // ----------------------------------------------------
        // 5. Формируем заголовок
        // ----------------------------------------------------

        GlfutHeader hdr{};

        std::memcpy(hdr.magic, GLFUT_MAGIC, 4);

        hdr.version = GLFUT_VERSION;

        hdr.flags =
            (compress ? GLFUT_FLAG_COMPRESSED : 0) |
            (encrypt ? GLFUT_FLAG_ENCRYPTED : 0);

        hdr.fileCount = static_cast<uint32_t>(outFiles.size());
        hdr.reserved = 0;

        hdr.tableOffset = tableOffset;
        hdr.dataOffset = dataOffset;
        hdr.fileSize = fileSize;

        std::memset(hdr.pad, 0, sizeof(hdr.pad));

        xorBlock(
            reinterpret_cast<uint8_t*>(&hdr),
            sizeof(hdr)
        );

        // ----------------------------------------------------
        // 6. Формируем таблицу
        // ----------------------------------------------------

        std::vector<GlfutEntry> entries(outFiles.size());

        for (size_t i = 0; i < outFiles.size(); ++i) {
            entries[i].nameLen =
                static_cast<uint16_t>(outFiles[i].relPath.size());

            entries[i].reserved = 0;
            entries[i].storedSize = outFiles[i].storedSize;
            entries[i].originalSize = outFiles[i].originalSize;
            entries[i].offset = dataOffsets[i];
        }

        if (!entries.empty()) {
            xorBlock(
                reinterpret_cast<uint8_t*>(entries.data()),
                entries.size() * sizeof(GlfutEntry),
                sizeof(hdr)
            );
        }

        // ----------------------------------------------------
        // 7. Формируем таблицу имён
        // ----------------------------------------------------

        std::vector<uint8_t> namesBuf(
            static_cast<size_t>(namesSize)
        );

        size_t p = 0;

        for (const auto& file : outFiles) {
            std::memcpy(
                namesBuf.data() + p,
                file.relPath.data(),
                file.relPath.size()
            );

            p += file.relPath.size();
        }

        if (!namesBuf.empty()) {
            for (size_t i = 0; i < namesBuf.size(); ++i) {
                namesBuf[i] ^= HEADER_XOR_KEY[i % 32];
            }
        }

        // ----------------------------------------------------
        // 8. Создаём временный файл
        // ----------------------------------------------------

        fs::path outputFile = fs::u8path(outputPath);

        if (outputFile.empty()) {
            FROS_LOG_ERR("VFS::PackFolder: invalid output path");
            return false;
        }

        fs::path parentDir = outputFile.parent_path();

        if (!parentDir.empty()) {
            fs::create_directories(parentDir, ec);

            if (ec) {
                FROS_LOG_ERR(
                    "VFS::PackFolder: cannot create output directory: %s",
                    ec.message().c_str()
                );
                return false;
            }
        }

        const auto timestamp =
            std::chrono::steady_clock::now()
            .time_since_epoch()
            .count();

        const std::string suffix =
            ".tmp." + std::to_string(timestamp);

        tempPath = outputFile;
        tempPath += suffix;

        backupPath = outputFile;
        backupPath += suffix + ".bak";

        std::ofstream out(
            tempPath,
            std::ios::binary | std::ios::trunc
        );

        if (!out.is_open()) {
            FROS_LOG_ERR(
                "VFS::PackFolder: cannot open temporary output '%s'",
                EngineConfig::PathToUtf8(tempPath).c_str()
            );
            return false;
        }

        auto writeChunk = [&out](
            const void* data,
            uint64_t size) -> bool {

                if (size == 0)
                    return true;

                if (size >
                    static_cast<uint64_t>(
                        std::numeric_limits<std::streamsize>::max())) {
                    return false;
                }

                out.write(
                    static_cast<const char*>(data),
                    static_cast<std::streamsize>(size)
                );

                return out.good();
            };

        bool writeOk = true;

        // Header.
        writeOk = writeChunk(&hdr, sizeof(hdr));

        // Entries.
        if (writeOk && !entries.empty()) {
            writeOk = writeChunk(
                entries.data(),
                entries.size() * sizeof(GlfutEntry)
            );
        }

        // Names.
        if (writeOk && !namesBuf.empty()) {
            writeOk = writeChunk(
                namesBuf.data(),
                namesBuf.size()
            );
        }

        // File data.
        for (const auto& file : outFiles) {
            if (!writeOk)
                break;

            if (encrypt) {
                writeOk = writeChunk(file.nonce, 12);
            }

            if (writeOk && !file.data.empty()) {
                writeOk = writeChunk(
                    file.data.data(),
                    file.data.size()
                );
            }
        }

        if (writeOk) {
            out.flush();
            writeOk = out.good();
        }

        out.close();

        if (out.fail())
            writeOk = false;

        if (!writeOk) {
            FROS_LOG_ERR(
                "VFS::PackFolder: failed while writing temporary pack"
            );

            fs::remove(tempPath, ec);
            return false;
        }

        // ----------------------------------------------------
        // 9. Проверяем фактический размер файла
        // ----------------------------------------------------

        uintmax_t actualSize = fs::file_size(tempPath, ec);

        if (ec || actualSize != fileSize) {
            FROS_LOG_ERR(
                "VFS::PackFolder: output size verification failed"
            );

            fs::remove(tempPath, ec);
            return false;
        }

        // ----------------------------------------------------
        // 10. Безопасно заменяем старый архив
        // ----------------------------------------------------

        bool hasOldFile = fs::exists(outputFile, ec);

        if (ec) {
            FROS_LOG_ERR(
                "VFS::PackFolder: cannot inspect existing output"
            );

            fs::remove(tempPath, ec);
            return false;
        }

        if (hasOldFile) {
            fs::rename(outputFile, backupPath, ec);

            if (ec) {
                FROS_LOG_ERR(
                    "VFS::PackFolder: cannot move old pack to backup: %s",
                    ec.message().c_str()
                );

                fs::remove(tempPath, ec);
                return false;
            }

            oldFileMoved = true;
        }

        ec.clear();

        fs::rename(tempPath, outputFile, ec);

        if (ec) {
            FROS_LOG_ERR(
                "VFS::PackFolder: cannot commit new pack: %s",
                ec.message().c_str()
            );

            if (oldFileMoved) {
                std::error_code rollbackError;

                fs::rename(
                    backupPath,
                    outputFile,
                    rollbackError
                );

                if (!rollbackError) {
                    oldFileMoved = false;
                    FROS_LOG_WARN(
                        "VFS: previous pack restored successfully"
                    );
                }
                else {
                    FROS_LOG_ERR(
                        "VFS: FAILED to restore previous pack! Backup: '%s'",
                        EngineConfig::PathToUtf8(backupPath).c_str()
                    );
                }
            }

            std::error_code cleanupError;
            fs::remove(tempPath, cleanupError);

            return false;
        }

        committed = true;

        // Старый архив больше не нужен.
        if (oldFileMoved) {
            std::error_code cleanupError;

            fs::remove(backupPath, cleanupError);

            if (cleanupError) {
                FROS_LOG_WARN(
                    "VFS: new pack installed, but backup could not be removed: '%s'",
                    EngineConfig::PathToUtf8(backupPath).c_str()
                );
            }

            oldFileMoved = false;
        }

        // ----------------------------------------------------
        // 11. Успешное завершение
        // ----------------------------------------------------

        FROS_LOG_INFO(
            "VFS: packed %zu files -> '%s' (%llu bytes)",
            outFiles.size(),
            outputPath.c_str(),
            static_cast<unsigned long long>(fileSize)
        );

        return true;
    }
    catch (const std::exception& e) {
        FROS_LOG_ERR(
            "VFS::PackFolder('%s') failed: %s",
            outputPath.c_str(),
            e.what()
        );

        std::error_code ec;

        if (oldFileMoved && !committed) {
            fs::rename(backupPath, fs::u8path(outputPath), ec);

            if (ec) {
                FROS_LOG_ERR(
                    "VFS: cannot restore old pack after exception. Backup: '%s'",
                    EngineConfig::PathToUtf8(backupPath).c_str()
                );
            }
        }

        if (!tempPath.empty()) {
            ec.clear();
            fs::remove(tempPath, ec);
        }

        return false;
    }
    catch (...) {
        FROS_LOG_ERR(
            "VFS::PackFolder('%s') failed (unknown error)",
            outputPath.c_str()
        );

        std::error_code ec;

        if (oldFileMoved && !committed) {
            fs::rename(backupPath, fs::u8path(outputPath), ec);
        }

        if (!tempPath.empty()) {
            ec.clear();
            fs::remove(tempPath, ec);
        }

        return false;
    }
}