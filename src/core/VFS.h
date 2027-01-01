#pragma once
#include <string>
#include <vector>
#include <unordered_map>
#include <cstdint>
#include <filesystem>

// Виртуальная файловая система:
//   - читает файлы из Resource/ (developer mode)
//   - читает файлы из .glfut-контейнеров (GameSDK/*.glfut и корень)
//   - режим выбирается через CVar res_PackMode
//     (0 = диск, 1 = pack + диск, 2 = только pack)
//
// Формат .glfut:
//   [XOR-обфусцированный GlfutHeader 48 байт]
//   [XOR-обфусцированная таблица GlfutEntry × N]
//   [XOR-обфусцированные имена (nameLen каждого entry)]
//   [data: блоки файлов подряд]
//
// Каждый блок данных:
//   если encrypt  → 12 байт nonce (ChaCha20, counter=1) + зашифрованный stored-блок
//   stored-блок:
//     если compress → 4 байта uncompressed_size + LZ4-блок
//     иначе         → сырые байты

class VFS {
public:
    static VFS& Get();

    bool Init();
    void Shutdown();
    void Reload();

    // Чтение
    bool ReadBytes(const std::string& relPath, std::vector<uint8_t>& out);
    bool ReadText(const std::string& relPath, std::string& out);
    bool Exists(const std::string& relPath) const;
    std::vector<std::string> ListFiles(const std::string& prefix = "") const;

    // Упаковка
    bool PackFolder(const std::string& folder, const std::string& outputPath,
        bool compress, bool encrypt);

    // Дисковый путь (первый существующий)
    std::string ResolvePathOnDisk(const std::string& relPath) const;

private:
    VFS() = default;

    struct VFSFile {
        std::filesystem::path sourcePack;   // "" = диск, иначе путь к .glfut
        uint64_t    offset = 0;   // от начала файла
        uint32_t    storedSize = 0;
        uint32_t    originalSize = 0;
        bool        compressed = false;
        bool        encrypted = false;
    };

    std::unordered_map<std::string, VFSFile> m_Entries;
    std::vector<std::filesystem::path> m_PackFiles;
    int  m_PackMode = 1;
    bool m_Initialized = false;

    bool LoadPack(const std::filesystem::path& glfutPath);
    void ScanPackFolder();
    void ScanResourceFolder();
    bool ReadFromPack(const VFSFile& vf, std::vector<uint8_t>& out);
};