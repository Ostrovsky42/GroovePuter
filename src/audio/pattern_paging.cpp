#include "pattern_paging.h"
#include "src/platform/gp_breadcrumb.h"

#if defined(ARDUINO)
#include <Arduino.h>
#include <SD.h>
#else
#include "../../platform_sdl/arduino_compat.h"
#endif

#include <atomic>
#include <cctype>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../platform/cardputer_material_publication_session.h"
#include "../platform/log.h"
#include "../storage/data_root.h"
#include "../../scene_storage.h"

namespace {

constexpr const char* kPatternRootDirectory = GroovePuterStorage::kPatternsDirectory;
constexpr const char* kProjectRootDirectory = GroovePuterStorage::kProjectsDirectory;
constexpr char kDefaultProjectName[] = "grooveputer_scene";
constexpr char kMagic[4] = {'G', 'P', 'P', 'G'};
constexpr char kMaterialIdentityMagic[4] = {'G', 'P', 'M', 'I'};
constexpr uint16_t kMaterialIdentityMetaVersion = 1;
constexpr uint32_t kCrcInitial = 0xFFFFFFFFu;
constexpr uint32_t kCrcPolynomial = 0xEDB88320u;

// Version 3 is the shared prefix. Version 4 appended materialKindBytes,
// version 5 appended materialIdBytes, and version 6 appends storageGeneration.
// Existing fields are never reordered so a reader can inspect the version
// before consuming the rest of the header.
struct PageFileHeaderV3 {
    char magic[4];
    uint16_t version;
    uint16_t headerSize;
    uint32_t payloadSize;
    uint32_t payloadCrc32;
    uint32_t layoutFingerprint;
    uint32_t synthABytes;
    uint32_t synthBBytes;
    uint32_t drumBytes;
};

struct PageFileHeaderV4 : PageFileHeaderV3 {
    uint32_t materialKindBytes;
};

struct PageFileHeaderV5 : PageFileHeaderV4 {
    uint32_t materialIdBytes;
};

struct PageFileHeaderV6 : PageFileHeaderV5 {
    uint32_t storageGeneration;
};

using PageFileHeader = PageFileHeaderV6;

struct MaterialIdentityMeta {
    char magic[4];
    uint16_t version;
    uint16_t size;
    uint32_t highWater;
    uint32_t crc32;
};

constexpr size_t kSynthBanksSize = sizeof(Bank<SynthPattern>) * kBankCount;
constexpr size_t kDrumBanksSize = sizeof(Bank<DrumPatternSet>) * kBankCount;
constexpr size_t kMaterialSlotCount =
    Scene::kMaterialVoices * Scene::kMaterialSlotsPerVoice;
constexpr size_t kMaterialKindsSize = sizeof(uint8_t) * kMaterialSlotCount;
constexpr size_t kMaterialIdsSize =
    sizeof(GroovePuterMaterial::MaterialId) * kMaterialSlotCount;

std::atomic<uint32_t> stagedTicket{0};
uint32_t nextTicket = 0;
Scene* stagedScene = nullptr;
int stagedIndex = -1;
uint32_t stagedHash = 0;
int residentIndex = -1;
uint32_t residentHash = 0;
// Page edits can also arrive without a SceneStorage argument. Guard the
// shared page namespace until a fresh boot successfully selects a project.
bool pageRecoveryBlocked = false;

std::string& activeProjectNameStorage() {
    static std::string projectName = kDefaultProjectName;
    return projectName;
}

std::atomic<int>& activePageIndexStorage() {
    static std::atomic<int> pageIndex{0};
    return pageIndex;
}

std::string normalizeProjectName(const std::string& projectName) {
    return projectName.empty() ? std::string(kDefaultProjectName) : projectName;
}

std::string encodeProjectName(const std::string& projectName) {
    const std::string normalized = normalizeProjectName(projectName);
    std::string encoded;
    encoded.reserve(normalized.size());
    static constexpr char kHex[] = "0123456789ABCDEF";
    for (unsigned char ch : normalized) {
        // '_' is the escape prefix and must itself be encoded. This keeps
        // "a b" (_20) distinct from a literal "a_20b" project name.
        if (std::isalnum(ch) || ch == '-') {
            encoded.push_back(static_cast<char>(ch));
        } else {
            encoded.push_back('_');
            encoded.push_back(kHex[(ch >> 4) & 0x0F]);
            encoded.push_back(kHex[ch & 0x0F]);
        }
    }
    return encoded.empty() ? std::string(kDefaultProjectName) : encoded;
}

std::string projectDirectoryFor(const std::string& projectName) {
    return std::string(kPatternRootDirectory) + "/" +
           encodeProjectName(projectName);
}

std::string pagePathFor(const std::string& projectName, int pageIndex) {
    char fileName[32];
    std::snprintf(fileName, sizeof(fileName), "/page_%02d.gpp", pageIndex);
    return projectDirectoryFor(projectName) + fileName;
}

std::string slotPathFor(const std::string& projectName, int pageIndex,
                        GroovePuterMaterial::PublicationSlot slot) {
    char fileName[32];
    std::snprintf(fileName, sizeof(fileName), "/page_%02d_%c.gpp", pageIndex,
                  GroovePuterMaterial::publicationSlotSuffix(slot));
    return projectDirectoryFor(projectName) + fileName;
}

std::string identityMetaPathFor(const std::string& projectName) {
    return projectDirectoryFor(projectName) + "/material_id.meta";
}

bool removeIfExists(const std::string& path);
bool copyFile(const std::string& sourcePath, const std::string& targetPath);

std::string songHarmonicPathFor(
    const std::string& projectName, uint8_t songSlot, uint8_t startPosition,
    GroovePuterMaterial::MaterialId anchorMaterialId,
    GroovePuterMaterial::MaterialVersionToken anchorVersion) {
    char fileName[64];
    std::snprintf(fileName, sizeof(fileName),
                  "/hgs_s%02u_p%03u_m%08lx_v%08lx%08lx.bin",
                  static_cast<unsigned>(songSlot),
                  static_cast<unsigned>(startPosition),
                  static_cast<unsigned long>(anchorMaterialId.value),
                  static_cast<unsigned long>(anchorVersion.high),
                  static_cast<unsigned long>(anchorVersion.low));
    return projectDirectoryFor(projectName) + fileName;
}

bool validSongHarmonicStorageKey(
    uint8_t songSlot, uint8_t startPosition,
    GroovePuterMaterial::MaterialId anchorMaterialId,
    GroovePuterMaterial::MaterialVersionToken anchorVersion) {
    return songSlot < 2 && startPosition < 128 && anchorMaterialId.valid() &&
           anchorVersion.valid();
}

bool stateHasSongHarmonicStorageKey(
    const GroovePuterHarmony::SongHarmonicState& state,
    GroovePuterMaterial::MaterialId anchorMaterialId,
    GroovePuterMaterial::MaterialVersionToken anchorVersion) {
    if (state.participantCount < 2) return false;
    for (uint8_t i = 0; i < state.participantCount; ++i) {
        const auto& participant = state.participants[i];
        if (participant.track == 0 &&
            participant.songPosition == state.startPosition) {
            return participant.materialId == anchorMaterialId &&
                   participant.version == anchorVersion;
        }
    }
    return false;
}

const GroovePuterHarmony::SongHarmonicParticipant* songHarmonicAnchor(
    const GroovePuterHarmony::SongHarmonicState& state) {
    for (uint8_t i = 0; i < state.participantCount; ++i) {
        const auto& participant = state.participants[i];
        if (participant.track == 0 &&
            participant.songPosition == state.startPosition) {
            return &participant;
        }
    }
    return nullptr;
}

SongHarmonicStorageStatus codecStorageStatus(
    GroovePuterHarmony::SongHarmonicCodecStatus status) {
    using GroovePuterHarmony::SongHarmonicCodecStatus;
    switch (status) {
        case SongHarmonicCodecStatus::Ok: return SongHarmonicStorageStatus::Ok;
        case SongHarmonicCodecStatus::InvalidInput:
            return SongHarmonicStorageStatus::InvalidInput;
        case SongHarmonicCodecStatus::InvalidData:
            return SongHarmonicStorageStatus::InvalidData;
        case SongHarmonicCodecStatus::Corrupt:
            return SongHarmonicStorageStatus::Corrupt;
        case SongHarmonicCodecStatus::UnsupportedVersion:
            return SongHarmonicStorageStatus::UnsupportedVersion;
        case SongHarmonicCodecStatus::BufferTooSmall:
            return SongHarmonicStorageStatus::InvalidData;
    }
    return SongHarmonicStorageStatus::InvalidData;
}

bool readSongHarmonicFile(const std::string& path, uint8_t* bytes,
                          size_t& size) {
    File file = SD.open(path.c_str(), FILE_READ);
    if (!file) return false;
    size = file.size();
    if (size == 0 || size > GroovePuterHarmony::kMaxSongHarmonicStateBytes) {
        file.close();
        return false;
    }
    size_t offset = 0;
    while (offset < size) {
        const size_t count = file.read(bytes + offset, size - offset);
        if (count == 0) {
            file.close();
            return false;
        }
        offset += count;
    }
    file.close();
    return true;
}

bool copySongHarmonicFiles(const std::string& sourceProject,
                           const std::string& targetProject) {
    File directory = SD.open(projectDirectoryFor(sourceProject).c_str(), FILE_READ);
    if (!directory || !directory.isDirectory()) {
        directory.close();
        return true;
    }
    bool ok = true;
    for (File entry = directory.openNextFile(); entry;
         entry = directory.openNextFile()) {
        GP_PROGRESS(FileOp, GroovePuterCrash::FileOpSite::CopyHarmonic);
        const char* rawName = entry.name();
        const char* baseName = rawName;
        for (const char* p = rawName; *p; ++p) {
            if (*p == '/') baseName = p + 1;
        }
        const std::string name(baseName);
        const bool isHarmonic = name.compare(0, 4, "hgs_") == 0;
        entry.close();
        if (!isHarmonic) continue;
        if (!copyFile(projectDirectoryFor(sourceProject) + "/" + name,
                      projectDirectoryFor(targetProject) + "/" + name)) {
            ok = false;
            break;
        }
    }
    directory.close();
    return ok;
}

bool clearSongHarmonicFilesFor(const std::string& projectName) {
    File directory = SD.open(projectDirectoryFor(projectName).c_str(), FILE_READ);
    if (!directory || !directory.isDirectory()) {
        directory.close();
        return true;
    }
    bool ok = true;
    for (File entry = directory.openNextFile(); entry;
         entry = directory.openNextFile()) {
        GP_PROGRESS(FileOp, GroovePuterCrash::FileOpSite::ClearHarmonic);
        const char* rawName = entry.name();
        const char* baseName = rawName;
        for (const char* p = rawName; *p; ++p) {
            if (*p == '/') baseName = p + 1;
        }
        const std::string name(baseName);
        const bool isHarmonic = name.compare(0, 4, "hgs_") == 0;
        const std::string path = projectDirectoryFor(projectName) + "/" + name;
        entry.close();
        if (isHarmonic && !removeIfExists(path)) ok = false;
    }
    directory.close();
    return ok;
}

std::string legacyPagePath(int pageIndex) {
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "%s/page_%02d.gpp",
                  kPatternRootDirectory, pageIndex);
    return std::string(buffer);
}

bool ensureRootDirectory() {
    if (!SD.exists(GroovePuterStorage::kDataRoot) &&
        !SD.mkdir(GroovePuterStorage::kDataRoot)) {
        return false;
    }
    return SD.exists(kPatternRootDirectory) || SD.mkdir(kPatternRootDirectory);
}

bool ensureProjectDirectory(const std::string& projectName) {
    if (pageRecoveryBlocked) return false;
    if (!ensureRootDirectory()) return false;
    const std::string directory = projectDirectoryFor(projectName);
    return SD.exists(directory.c_str()) || SD.mkdir(directory.c_str());
}

bool removeIfExists(const std::string& path) {
    return !SD.exists(path.c_str()) || SD.remove(path.c_str());
}

bool copyFile(const std::string& sourcePath, const std::string& targetPath) {
    File source = SD.open(sourcePath.c_str(), FILE_READ);
    if (!source) return false;

    if (!removeIfExists(targetPath)) {
        source.close();
        return false;
    }
    File target = SD.open(targetPath.c_str(), FILE_WRITE);
    if (!target) {
        source.close();
        return false;
    }

    uint8_t buffer[512];
    bool ok = true;
    uint32_t bytesSinceProgress = 0;
    while (source.available()) {
        const size_t readCount = source.read(buffer, sizeof(buffer));
        if (readCount == 0) {
            ok = false;
            break;
        }
        if (target.write(buffer, readCount) != readCount) {
            ok = false;
            break;
        }
        // Bounded copy: a progress mark and watchdog feed every 8 KB.
        bytesSinceProgress += static_cast<uint32_t>(readCount);
        if (bytesSinceProgress >= 8192u) {
            bytesSinceProgress = 0;
            GP_PROGRESS(FileOp, GroovePuterCrash::FileOpSite::CopyBlock);
        }
    }
    target.flush();
    source.close();
    target.close();

    if (!ok) removeIfExists(targetPath);
    return ok;
}

// Melody payloads live beside, rather than inside, the resident Pattern pages.
std::string melodyDirectoryFor(const std::string& projectName) {
    return std::string(kProjectRootDirectory) + "/" + projectName + "/melody";
}

bool clearProjectMelodiesFor(const std::string& projectName) {
    const std::string path = melodyDirectoryFor(projectName);
    if (!SD.exists(path.c_str())) return true;
    File directory = SD.open(path.c_str(), FILE_READ);
    if (!directory || !directory.isDirectory()) return false;
    bool ok = true;
    for (File entry = directory.openNextFile(); entry;
         entry = directory.openNextFile()) {
        GP_PROGRESS(FileOp, GroovePuterCrash::FileOpSite::ClearMelody);
        const bool nested = entry.isDirectory();
        std::string leaf = entry.name();
        leaf = leaf.substr(leaf.find_last_of('/') + 1);
        entry.close();
        if (nested || !removeIfExists(path + "/" + leaf)) ok = false;
    }
    directory.close();
    return ok;
}

bool copyProjectMelodies(const std::string& sourceProject,
                         const std::string& targetProject) {
    const std::string source = melodyDirectoryFor(sourceProject);
    if (!SD.exists(source.c_str())) return true;
    const std::string targetProjectPath = std::string(kProjectRootDirectory) + "/" + targetProject;
    const std::string target = melodyDirectoryFor(targetProject);
    for (const auto& directory : {std::string(kProjectRootDirectory), targetProjectPath, target}) {
        if (!SD.exists(directory.c_str()) && !SD.mkdir(directory.c_str())) return false;
    }
    File directory = SD.open(source.c_str(), FILE_READ);
    if (!directory || !directory.isDirectory()) return false;
    bool ok = true;
    for (File entry = directory.openNextFile(); entry;
         entry = directory.openNextFile()) {
        GP_PROGRESS(FileOp, GroovePuterCrash::FileOpSite::CopyMelody);
        const bool nested = entry.isDirectory();
        std::string leaf = entry.name();
        leaf = leaf.substr(leaf.find_last_of('/') + 1);
        entry.close();
        // Copy both committed generations and legacy payloads, never scratch.
        if (nested || leaf.size() < 5 ||
            leaf.compare(leaf.size() - 5, 5, ".gpml") != 0) continue;
        if (!copyFile(source + "/" + leaf, target + "/" + leaf)) {
            ok = false;
            break;
        }
    }
    directory.close();
    return ok;
}

bool clearProjectPagesFor(const std::string& projectName) {
    bool ok = true;
    for (int page = 0; page < kMaxPages; ++page) {
        GP_PROGRESS(FileOp, GroovePuterCrash::FileOpSite::ClearPages);
        const std::string mainPath = pagePathFor(projectName, page);
        ok = removeIfExists(mainPath) && ok;
        ok = removeIfExists(mainPath + ".tmp") && ok;
        ok = removeIfExists(mainPath + ".bak") && ok;
        ok = removeIfExists(slotPathFor(projectName, page, GroovePuterMaterial::PublicationSlot::SlotA)) && ok;
        ok = removeIfExists(slotPathFor(projectName, page, GroovePuterMaterial::PublicationSlot::SlotB)) && ok;
        GroovePuterPlatform::clearMaterialPublication(projectName, page);
    }
    ok = PatternPagingService::clearSongHarmonicStorage(projectName) && ok;
    ok = clearProjectMelodiesFor(projectName) && ok;
    // Material identity high-water is intentionally not removed here. Address
    // reuse after Clear must still receive a fresh identity in the same project.
    return ok;
}

bool projectHasAnyPage(const std::string& projectName) {
    for (int page = 0; page < kMaxPages; ++page) {
        const std::string mainPath = pagePathFor(projectName, page);
        if (SD.exists(mainPath.c_str()) ||
            SD.exists((mainPath + ".bak").c_str()) ||
            SD.exists(slotPathFor(projectName, page, GroovePuterMaterial::PublicationSlot::SlotA).c_str()) ||
            SD.exists(slotPathFor(projectName, page, GroovePuterMaterial::PublicationSlot::SlotB).c_str())) {
            return true;
        }
    }
    return false;
}

bool migrateLegacyPages(const std::string& targetProject) {
    if (projectHasAnyPage(targetProject)) return true;

    bool hasLegacy = false;
    for (int page = 0; page < kMaxPages; ++page) {
        GP_PROGRESS(FileOp, GroovePuterCrash::FileOpSite::MigrateLegacy);
        const std::string legacyMain = legacyPagePath(page);
        if (SD.exists(legacyMain.c_str()) ||
            SD.exists((legacyMain + ".bak").c_str()) ||
            SD.exists((legacyMain + ".tmp").c_str())) {
            hasLegacy = true;
            break;
        }
    }
    if (!hasLegacy) return true;
    if (!ensureProjectDirectory(targetProject)) return false;

    for (int page = 0; page < kMaxPages; ++page) {
        GP_PROGRESS(FileOp, GroovePuterCrash::FileOpSite::MigrateLegacy);
        const std::string legacyMain = legacyPagePath(page);
        const std::string targetMain = pagePathFor(targetProject, page);
        if (SD.exists(legacyMain.c_str()) &&
            !copyFile(legacyMain, targetMain)) {
            clearProjectPagesFor(targetProject);
            return false;
        }
        if (SD.exists((legacyMain + ".bak").c_str()) &&
            !copyFile(legacyMain + ".bak", targetMain + ".bak")) {
            clearProjectPagesFor(targetProject);
            return false;
        }
    }

    bool removed = true;
    for (int page = 0; page < kMaxPages; ++page) {
        GP_PROGRESS(FileOp, GroovePuterCrash::FileOpSite::MigrateLegacy);
        const std::string legacyMain = legacyPagePath(page);
        removed = removeIfExists(legacyMain) && removed;
        removed = removeIfExists(legacyMain + ".tmp") && removed;
        removed = removeIfExists(legacyMain + ".bak") && removed;
    }
    return removed;
}

uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t length) {
    for (size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = 0u - (crc & 1u);
            crc = (crc >> 1u) ^ (kCrcPolynomial & mask);
        }
    }
    return crc;
}

uint32_t finalizeCrc(uint32_t crc) {
    return crc ^ 0xFFFFFFFFu;
}

bool writeAll(File& file, const void* data, size_t length) {
    return file.write(reinterpret_cast<const uint8_t*>(data), length) == length;
}

bool readAll(File& file, void* data, size_t length) {
    return file.read(reinterpret_cast<uint8_t*>(data), length) == length;
}

MaterialIdentityMeta makeIdentityMeta(uint32_t highWater) {
    MaterialIdentityMeta meta{};
    std::memcpy(meta.magic, kMaterialIdentityMagic, sizeof(meta.magic));
    meta.version = kMaterialIdentityMetaVersion;
    meta.size = static_cast<uint16_t>(sizeof(MaterialIdentityMeta));
    meta.highWater = highWater;
    uint32_t crc = kCrcInitial;
    crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(&meta),
                      offsetof(MaterialIdentityMeta, crc32));
    meta.crc32 = finalizeCrc(crc);
    return meta;
}

bool readIdentityMeta(const std::string& path, uint32_t& highWater) {
    File file = SD.open(path.c_str(), FILE_READ);
    if (!file) return false;
    if (file.size() != sizeof(MaterialIdentityMeta)) {
        file.close();
        return false;
    }
    MaterialIdentityMeta meta{};
    const bool read = readAll(file, &meta, sizeof(meta));
    file.close();
    if (!read ||
        std::memcmp(meta.magic, kMaterialIdentityMagic, sizeof(meta.magic)) != 0 ||
        meta.version != kMaterialIdentityMetaVersion ||
        meta.size != sizeof(MaterialIdentityMeta)) {
        return false;
    }
    uint32_t crc = kCrcInitial;
    crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(&meta),
                      offsetof(MaterialIdentityMeta, crc32));
    if (finalizeCrc(crc) != meta.crc32) return false;
    highWater = meta.highWater;
    return true;
}

bool loadIdentityHighWater(const std::string& projectName, uint32_t& highWater) {
    const std::string mainPath = identityMetaPathFor(projectName);
    const std::string backupPath = mainPath + ".bak";
    const std::string temporaryPath = mainPath + ".tmp";
    const std::string paths[] = {mainPath, backupPath, temporaryPath};

    bool sawAny = false;
    bool sawValid = false;
    uint32_t highest = 0;
    for (const std::string& path : paths) {
        if (!SD.exists(path.c_str())) continue;
        sawAny = true;
        uint32_t candidate = 0;
        if (!readIdentityMeta(path, candidate)) continue;
        sawValid = true;
        if (candidate > highest) highest = candidate;
    }
    if (sawAny && !sawValid) return false;
    highWater = highest;
    return true;
}

bool writeIdentityHighWater(const std::string& projectName, uint32_t highWater) {
    if (!ensureProjectDirectory(projectName)) return false;
    const std::string mainPath = identityMetaPathFor(projectName);
    const std::string temporaryPath = mainPath + ".tmp";
    const std::string backupPath = mainPath + ".bak";

    if (!removeIfExists(temporaryPath)) return false;
    const MaterialIdentityMeta meta = makeIdentityMeta(highWater);
    File file = SD.open(temporaryPath.c_str(), FILE_WRITE);
    if (!file) return false;
    const bool wrote = writeAll(file, &meta, sizeof(meta));
    file.flush();
    file.close();

    uint32_t verified = 0;
    if (!wrote || !readIdentityMeta(temporaryPath, verified) ||
        verified != highWater) {
        removeIfExists(temporaryPath);
        return false;
    }

    removeIfExists(backupPath);
    const bool hadMain = SD.exists(mainPath.c_str());
    if (hadMain && !SD.rename(mainPath.c_str(), backupPath.c_str())) {
        removeIfExists(temporaryPath);
        return false;
    }
    if (!SD.rename(temporaryPath.c_str(), mainPath.c_str())) {
        if (hadMain) SD.rename(backupPath.c_str(), mainPath.c_str());
        removeIfExists(temporaryPath);
        return false;
    }
    // main now holds the committed high-water. Mirror it into ".bak" so that
    // losing main later cannot resurrect an older value (which would reissue
    // published MaterialIds). On failure the advanced main is NOT rolled
    // back: the caller fails closed and the skipped ids are a benign gap.
    uint32_t mirrored = 0;
    if (!copyFile(mainPath, backupPath) ||
        !readIdentityMeta(backupPath, mirrored) || mirrored != highWater) {
        removeIfExists(backupPath);
        return false;
    }
    return true;
}

void collectMaterialKinds(const Scene& scene, uint8_t* kinds) {
    size_t index = 0;
    for (int voice = 0; voice < Scene::kMaterialVoices; ++voice) {
        for (int slot = 0; slot < Scene::kMaterialSlotsPerVoice; ++slot) {
            kinds[index++] = static_cast<uint8_t>(
                scene.materialSlots[voice][slot].kind);
        }
    }
}

void collectMaterialIds(
    const Scene& scene, GroovePuterMaterial::MaterialId* ids) {
    size_t index = 0;
    for (int voice = 0; voice < Scene::kMaterialVoices; ++voice) {
        for (int slot = 0; slot < Scene::kMaterialSlotsPerVoice; ++slot) {
            ids[index++] = scene.materialSlots[voice][slot].id;
        }
    }
}

void resetMaterialMetadata(Scene& scene) {
    for (int voice = 0; voice < Scene::kMaterialVoices; ++voice) {
        for (int slot = 0; slot < Scene::kMaterialSlotsPerVoice; ++slot) {
            scene.materialSlots[voice][slot] =
                GroovePuterMaterial::MaterialSlotDescriptor{};
        }
    }
}

uint32_t legacyPayloadSize() {
    return static_cast<uint32_t>(kSynthBanksSize * 2u + kDrumBanksSize);
}

uint32_t kindOnlyPayloadSize() {
    return legacyPayloadSize() + static_cast<uint32_t>(kMaterialKindsSize);
}

uint32_t payloadSize() {
    return kindOnlyPayloadSize() + static_cast<uint32_t>(kMaterialIdsSize);
}

uint32_t layoutFingerprint() {
    const uint32_t values[] = {
        static_cast<uint32_t>(sizeof(DrumStep)),
        static_cast<uint32_t>(sizeof(DrumPatternSet)),
        static_cast<uint32_t>(sizeof(SynthStep)),
        static_cast<uint32_t>(sizeof(SynthPattern)),
        static_cast<uint32_t>(sizeof(Bank<DrumPatternSet>)),
        static_cast<uint32_t>(sizeof(Bank<SynthPattern>)),
        static_cast<uint32_t>(kBankCount),
        static_cast<uint32_t>(Bank<SynthPattern>::kPatterns),
        static_cast<uint32_t>(DrumPatternSet::kVoices),
        static_cast<uint32_t>(DrumPattern::kSteps),
        static_cast<uint32_t>(SynthPattern::kSteps),
    };

    uint32_t hash = 2166136261u;
    for (uint32_t value : values) {
        for (int byte = 0; byte < 4; ++byte) {
            hash ^= static_cast<uint8_t>((value >> (byte * 8)) & 0xFFu);
            hash *= 16777619u;
        }
    }
    return hash;
}

PageFileHeader makeHeader(const Scene& scene, uint32_t storageGeneration = 0) {
    uint8_t kinds[kMaterialSlotCount]{};
    GroovePuterMaterial::MaterialId ids[kMaterialSlotCount]{};
    collectMaterialKinds(scene, kinds);
    collectMaterialIds(scene, ids);

    uint32_t crc = kCrcInitial;
    crc = crc32Update(crc,
        reinterpret_cast<const uint8_t*>(scene.synthABanks),
        sizeof(scene.synthABanks));
    crc = crc32Update(crc,
        reinterpret_cast<const uint8_t*>(scene.synthBBanks),
        sizeof(scene.synthBBanks));
    crc = crc32Update(crc,
        reinterpret_cast<const uint8_t*>(scene.drumBanks),
        sizeof(scene.drumBanks));
    crc = crc32Update(crc, kinds, sizeof(kinds));
    crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(ids), sizeof(ids));

    PageFileHeader header{};
    std::memcpy(header.magic, kMagic, sizeof(kMagic));
    header.version = PatternPagingService::kDualGenFormatVersion;
    header.headerSize = static_cast<uint16_t>(sizeof(PageFileHeaderV6));
    header.payloadSize = payloadSize();
    header.payloadCrc32 = finalizeCrc(crc);
    header.layoutFingerprint = layoutFingerprint();
    header.synthABytes = sizeof(scene.synthABanks);
    header.synthBBytes = sizeof(scene.synthBBanks);
    header.drumBytes = sizeof(scene.drumBanks);
    header.materialKindBytes = static_cast<uint32_t>(kMaterialKindsSize);
    header.materialIdBytes = static_cast<uint32_t>(kMaterialIdsSize);
    header.storageGeneration = storageGeneration;
    return header;
}

bool headerCommonIsValid(const PageFileHeaderV3& header) {
    return std::memcmp(header.magic, kMagic, sizeof(kMagic)) == 0 &&
           header.layoutFingerprint == layoutFingerprint() &&
           header.synthABytes == kSynthBanksSize &&
           header.synthBBytes == kSynthBanksSize &&
           header.drumBytes == kDrumBanksSize;
}

bool headerIsValid(const PageFileHeader& header, size_t fileSize) {
    if (!headerCommonIsValid(header)) return false;
    if (header.version == PatternPagingService::kDualGenFormatVersion) {
        return header.headerSize == sizeof(PageFileHeaderV6) &&
               header.payloadSize == payloadSize() &&
               header.materialKindBytes == kMaterialKindsSize &&
               header.materialIdBytes == kMaterialIdsSize &&
               fileSize == sizeof(PageFileHeaderV6) + header.payloadSize;
    }
    if (header.version == PatternPagingService::kLegacyV5FormatVersion) {
        return header.headerSize == sizeof(PageFileHeaderV5) &&
               header.payloadSize == payloadSize() &&
               header.materialKindBytes == kMaterialKindsSize &&
               header.materialIdBytes == kMaterialIdsSize &&
               fileSize == sizeof(PageFileHeaderV5) + header.payloadSize;
    }
    if (header.version == PatternPagingService::kKindOnlyFormatVersion) {
        return header.headerSize == sizeof(PageFileHeaderV4) &&
               header.payloadSize == kindOnlyPayloadSize() &&
               header.materialKindBytes == kMaterialKindsSize &&
               fileSize == sizeof(PageFileHeaderV4) + header.payloadSize;
    }
    if (header.version == PatternPagingService::kLegacyFormatVersion) {
        return header.headerSize == sizeof(PageFileHeaderV3) &&
               header.payloadSize == legacyPayloadSize() &&
               fileSize == sizeof(PageFileHeaderV3) + header.payloadSize;
    }
    return false;
}

bool readAndValidatePageData(const std::string& path, Scene* staging,
    PatternPagingService::PageMaterialDescriptors* descriptors,
    uint32_t* outGeneration) {
    File file = SD.open(path.c_str(), FILE_READ);
    if (!file) return false;

    PageFileHeader header{};
    if (!readAll(file, static_cast<PageFileHeaderV3*>(&header),
                 sizeof(PageFileHeaderV3))) {
        file.close();
        return false;
    }

    const bool hasMaterialKinds =
        header.version == PatternPagingService::kKindOnlyFormatVersion ||
        header.version == PatternPagingService::kLegacyV5FormatVersion ||
        header.version == PatternPagingService::kDualGenFormatVersion;
    const bool hasMaterialIds =
        header.version == PatternPagingService::kLegacyV5FormatVersion ||
        header.version == PatternPagingService::kDualGenFormatVersion;
    const bool hasStorageGeneration =
        header.version == PatternPagingService::kDualGenFormatVersion;

    if (hasMaterialKinds &&
        !readAll(file, &header.materialKindBytes,
                 sizeof(header.materialKindBytes))) {
        file.close();
        return false;
    }
    if (hasMaterialIds &&
        !readAll(file, &header.materialIdBytes,
                 sizeof(header.materialIdBytes))) {
        file.close();
        return false;
    }
    if (hasStorageGeneration &&
        !readAll(file, &header.storageGeneration,
                 sizeof(header.storageGeneration))) {
        file.close();
        return false;
    }
    if (!headerIsValid(header, file.size())) {
        file.close();
        return false;
    }
    if (outGeneration) {
        *outGeneration = hasStorageGeneration ? header.storageGeneration : 0;
    }

    uint32_t crc = kCrcInitial;
    if (staging) {
        if (!readAll(file, staging->synthABanks, sizeof(staging->synthABanks)) ||
            !readAll(file, staging->synthBBanks, sizeof(staging->synthBBanks)) ||
            !readAll(file, staging->drumBanks, sizeof(staging->drumBanks))) return false;
        crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(staging->synthABanks), sizeof(staging->synthABanks));
        crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(staging->synthBBanks), sizeof(staging->synthBBanks));
        crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(staging->drumBanks), sizeof(staging->drumBanks));
    } else {
        // Validate banks without retaining them: the parsed resident candidate
        // must stay intact while another page's material is inspected.
        uint8_t chunk[64];
        size_t remaining = kSynthBanksSize * 2 + kDrumBanksSize;
        while (remaining) {
            const size_t count = std::min(remaining, sizeof(chunk));
            if (!readAll(file, chunk, count)) return false;
            crc = crc32Update(crc, chunk, count);
            remaining -= count;
        }
    }

    uint8_t kinds[kMaterialSlotCount]{};
    GroovePuterMaterial::MaterialId ids[kMaterialSlotCount]{};
    if (hasMaterialKinds) {
        if (!readAll(file, kinds, sizeof(kinds))) {
            file.close();
            return false;
        }
        for (size_t index = 0; index < kMaterialSlotCount; ++index) {
            if (!GroovePuterMaterial::validKindValue(kinds[index])) {
                file.close();
                return false;
            }
        }
    }
    if (hasMaterialIds) {
        if (!readAll(file, ids, sizeof(ids))) {
            file.close();
            return false;
        }
    }
    file.close();

    if (hasMaterialKinds) crc = crc32Update(crc, kinds, sizeof(kinds));
    if (hasMaterialIds) {
        crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(ids), sizeof(ids));
    }
    if (finalizeCrc(crc) != header.payloadCrc32) return false;
    if (staging) resetMaterialMetadata(*staging);
    for (size_t index = 0; index < kMaterialSlotCount; ++index) {
        GroovePuterMaterial::MaterialSlotDescriptor value{};
        if (hasMaterialKinds) value.kind = static_cast<GroovePuterMaterial::MaterialKind>(kinds[index]);
        if (hasMaterialIds) value.id = ids[index];
        if (staging) staging->materialSlots[index / Scene::kMaterialSlotsPerVoice]
                                            [index % Scene::kMaterialSlotsPerVoice] = value;
        if (descriptors) (*descriptors)[index] = value;
    }
    return true;
}

bool readAndValidatePage(const std::string& path, Scene& staging, uint32_t* generation = nullptr) {
    return readAndValidatePageData(path, &staging, nullptr, generation);
}

template <typename Read>
bool readPageCandidate(int pageIndex, Read&& read) {
    if (pageRecoveryBlocked) return false;
    const std::string& proj = activeProjectNameStorage();
    bool loaded = false;

    // 1. Try NVS publication record
    GroovePuterMaterial::MaterialPublicationRecord pub{};
    if (GroovePuterPlatform::loadMaterialPublication(proj, pageIndex, pub)) {
        auto primarySlot = static_cast<GroovePuterMaterial::PublicationSlot>(pub.slot);
        auto altSlot = GroovePuterMaterial::alternateSlot(primarySlot);
        const std::string primaryPath = slotPathFor(proj, pageIndex, primarySlot);
        const std::string altPath = slotPathFor(proj, pageIndex, altSlot);

        if (read(primaryPath, nullptr)) {
            loaded = true;
        } else if (read(altPath, nullptr)) {
            loaded = true;
        }
    }

    // 2. If NVS not available or both failed, probe slot A and slot B
    if (!loaded) {
        const std::string pathA = slotPathFor(proj, pageIndex, GroovePuterMaterial::PublicationSlot::SlotA);
        const std::string pathB = slotPathFor(proj, pageIndex, GroovePuterMaterial::PublicationSlot::SlotB);
        uint32_t genA = 0;
        bool validA = read(pathA, &genA);
        if (validA) {
            uint32_t genB = 0;
            File fb = SD.open(pathB.c_str(), FILE_READ);
            bool bMightBeNewer = false;
            if (fb) {
                PageFileHeader h{};
                if (readAll(fb, static_cast<PageFileHeaderV3*>(&h), sizeof(PageFileHeaderV3)) &&
                    h.version == PatternPagingService::kDualGenFormatVersion) {
                    if (readAll(fb, &h.materialKindBytes, sizeof(h.materialKindBytes)) &&
                        readAll(fb, &h.materialIdBytes, sizeof(h.materialIdBytes)) &&
                        readAll(fb, &h.storageGeneration, sizeof(h.storageGeneration))) {
                        if (h.storageGeneration > genA) bMightBeNewer = true;
                    }
                }
                fb.close();
            }
            if (bMightBeNewer) {
                if (read(pathB, &genB)) {
                    loaded = true;
                } else {
                    loaded = read(pathA, &genA);
                }
            } else {
                loaded = true;
            }
        } else {
            uint32_t genB = 0;
            if (read(pathB, &genB)) {
                loaded = true;
            }
        }
    }

    // 3. Fallback to legacy single file and backup
    if (!loaded) {
        const std::string mainPath = pagePathFor(proj, pageIndex);
        const std::string oldBackupPath = pagePathFor(proj, pageIndex) + ".bak";
        loaded = read(mainPath, nullptr);
        if (!loaded) loaded = read(oldBackupPath, nullptr);
    }

    return loaded;

}


bool commitTemporaryPage(const std::string& mainPath,
                         const std::string& temporaryPath,
                         const std::string& oldBackupPath) {
    SD.remove(oldBackupPath.c_str());
    const bool hadMain = SD.exists(mainPath.c_str());

    if (hadMain && !SD.rename(mainPath.c_str(), oldBackupPath.c_str())) {
        SD.remove(temporaryPath.c_str());
        return false;
    }

    if (!SD.rename(temporaryPath.c_str(), mainPath.c_str())) {
        if (hadMain) SD.rename(oldBackupPath.c_str(), mainPath.c_str());
        SD.remove(temporaryPath.c_str());
        return false;
    }
    return true;
}

}  // namespace

bool PatternPagingService::validPageIndex(int pageIndex) {
    return pageIndex >= 0 && pageIndex < kMaxPages;
}

bool PatternPagingService::setProjectName(const std::string& projectName) {
    invalidateResidentPage();
    const std::string normalized = normalizeProjectName(projectName);
    std::string& active = activeProjectNameStorage();
    const std::string previous = active;
    active = normalized;
    if (!ensureDirectory() || !migrateLegacyPages(active)) {
        active = previous;
        ensureDirectory();
        return false;
    }
    return true;
}

const std::string& PatternPagingService::currentProjectName() {
    return activeProjectNameStorage();
}

void PatternPagingService::restoreProjectNameInMemory(const std::string& projectName) {
    invalidateResidentPage();
    activeProjectNameStorage() = normalizeProjectName(projectName);
}

void PatternPagingService::resetLoadedPageIndex() {
    invalidateResidentPage();
    activePageIndexStorage() = 0;
}

int PatternPagingService::activePageIndex() {
    return activePageIndexStorage();
}

GroovePuterMaterial::MaterialIdReservation
PatternPagingService::reserveMaterialIds(uint8_t count) {
    if (count == 0 || count > 8) return {};
    if (!ensureDirectory()) return {};
    uint32_t highWater = 0;
    if (!loadIdentityHighWater(activeProjectNameStorage(), highWater)) return {};
    if (highWater > 0xFFFFFFFFu - count) return {};
    const uint32_t first = highWater + 1u;
    if (first == 0) return {};
    const uint32_t next = highWater + static_cast<uint32_t>(count);
    if (!writeIdentityHighWater(activeProjectNameStorage(), next)) {
        return {};
    }
    return GroovePuterMaterial::MaterialIdReservation{
        GroovePuterMaterial::MaterialId{first}, count};
}

GroovePuterMaterial::MaterialId PatternPagingService::allocateMaterialId() {
    return reserveMaterialIds(1).first;
}

bool PatternPagingService::ensureDirectory() {
    return ensureProjectDirectory(activeProjectNameStorage());
}

bool PatternPagingService::clearSongHarmonicStorage(
    const std::string& projectName) {
    return !pageRecoveryBlocked && clearSongHarmonicFilesFor(projectName);
}

std::string PatternPagingService::projectDirectory(
    const std::string& projectName) {
    return projectDirectoryFor(projectName);
}

std::string PatternPagingService::pagePathForProject(
    const std::string& projectName, int pageIndex) {
    return pagePathFor(projectName, pageIndex);
}

std::string PatternPagingService::pagePath(int pageIndex) {
    return pagePathFor(activeProjectNameStorage(), pageIndex);
}

std::string PatternPagingService::tempPath(int pageIndex) {
    return pagePath(pageIndex) + ".tmp";
}

std::string PatternPagingService::backupPath(int pageIndex) {
    return pagePath(pageIndex) + ".bak";
}

std::string PatternPagingService::slotPath(int pageIndex,
                                          GroovePuterMaterial::PublicationSlot slot) {
    return slotPathFor(activeProjectNameStorage(), pageIndex, slot);
}

std::string PatternPagingService::slotPathForProject(
    const std::string& projectName, int pageIndex,
    GroovePuterMaterial::PublicationSlot slot) {
    return slotPathFor(projectName, pageIndex, slot);
}

uint32_t PatternPagingService::activeStorageGeneration(int pageIndex) {
    if (!validPageIndex(pageIndex)) return 0;
    const std::string& proj = activeProjectNameStorage();
    GroovePuterMaterial::MaterialPublicationRecord pub{};
    if (GroovePuterPlatform::loadMaterialPublication(proj, pageIndex, pub)) {
        return pub.storageGeneration;
    }
    const std::string pathA = slotPathFor(proj, pageIndex, GroovePuterMaterial::PublicationSlot::SlotA);
    const std::string pathB = slotPathFor(proj, pageIndex, GroovePuterMaterial::PublicationSlot::SlotB);
    uint32_t genA = 0, genB = 0;
    bool hasA = SD.exists(pathA.c_str());
    bool hasB = SD.exists(pathB.c_str());
    if (hasA || hasB) {
        Scene& staging = sceneTransactionScratch();
        bool validA = hasA && readAndValidatePage(pathA, staging, &genA);
        bool validB = hasB && readAndValidatePage(pathB, staging, &genB);
        if (validA && validB) return genA >= genB ? genA : genB;
        if (validA) return genA;
        if (validB) return genB;
    }
    return 0;
}

GroovePuterMaterial::PublicationSlot PatternPagingService::activePublicationSlot(int pageIndex) {
    if (!validPageIndex(pageIndex)) return GroovePuterMaterial::PublicationSlot::None;
    const std::string& proj = activeProjectNameStorage();
    GroovePuterMaterial::MaterialPublicationRecord pub{};
    if (GroovePuterPlatform::loadMaterialPublication(proj, pageIndex, pub)) {
        return static_cast<GroovePuterMaterial::PublicationSlot>(pub.slot);
    }
    const std::string pathA = slotPathFor(proj, pageIndex, GroovePuterMaterial::PublicationSlot::SlotA);
    const std::string pathB = slotPathFor(proj, pageIndex, GroovePuterMaterial::PublicationSlot::SlotB);
    uint32_t genA = 0, genB = 0;
    bool hasA = SD.exists(pathA.c_str());
    bool hasB = SD.exists(pathB.c_str());
    if (hasA || hasB) {
        Scene& staging = sceneTransactionScratch();
        bool validA = hasA && readAndValidatePage(pathA, staging, &genA);
        bool validB = hasB && readAndValidatePage(pathB, staging, &genB);
        if (validA && validB) {
            return (genA >= genB) ? GroovePuterMaterial::PublicationSlot::SlotA
                                  : GroovePuterMaterial::PublicationSlot::SlotB;
        }
        if (validA) return GroovePuterMaterial::PublicationSlot::SlotA;
        if (validB) return GroovePuterMaterial::PublicationSlot::SlotB;
    }
    return GroovePuterMaterial::PublicationSlot::None;
}

bool PatternPagingService::savePage(int pageIndex, const Scene& scene) {
    return writePage(pageIndex, scene, false);
}

bool PatternPagingService::savePageSnapshot(int pageIndex, const Scene& scene,
                                            uint32_t previousGeneration) {
    return writePage(pageIndex, scene, false, false, previousGeneration + 1, true);
}

bool PatternPagingService::saveInitialProjectPage(const Scene& scene) {
    return writePage(0, scene, true);
}

void PatternPagingService::discardInitialProjectPage() {
    if (pageRecoveryBlocked) return;
    invalidateResidentPage();
    SD.remove(pagePath(0).c_str());
}

bool PatternPagingService::writePage(int pageIndex, const Scene& scene, bool newProject,
                                     bool deferPublication, uint32_t initialGeneration, bool generationKnown) {
    invalidateResidentPage();
    if (!validPageIndex(pageIndex) || !ensureDirectory()) return false;

    const std::string& proj = activeProjectNameStorage();
    const std::string mainPath = pagePath(pageIndex);
    const std::string temporaryPath = tempPath(pageIndex);
    const std::string oldBackupPath = backupPath(pageIndex);
    if (newProject) {
        if (pageExists(pageIndex) || SD.exists(temporaryPath.c_str())) return false;
    } else {
        SD.remove(temporaryPath.c_str());
    }

    uint8_t kinds[kMaterialSlotCount]{};
    GroovePuterMaterial::MaterialId ids[kMaterialSlotCount]{};
    collectMaterialKinds(scene, kinds);
    collectMaterialIds(scene, ids);

    // A new scene is already in the transaction scratch. Avoid looking for
    // a previous generation, which can read slot files into that same buffer.
    const uint32_t nextGen = (newProject || generationKnown) ? initialGeneration : activeStorageGeneration(pageIndex) + 1;

    const PageFileHeader header = makeHeader(scene, nextGen);
    File file = SD.open(temporaryPath.c_str(), FILE_WRITE);
    if (!file) return false;

    const bool wrote =
        writeAll(file, &header, sizeof(header)) &&
        writeAll(file, scene.synthABanks, sizeof(scene.synthABanks)) &&
        writeAll(file, scene.synthBBanks, sizeof(scene.synthBBanks)) &&
        writeAll(file, scene.drumBanks, sizeof(scene.drumBanks)) &&
        writeAll(file, kinds, sizeof(kinds)) &&
        writeAll(file, ids, sizeof(ids));
    file.flush();
    file.close();

    Scene& staging = sceneTransactionScratch();
    if (!wrote || !readAndValidatePage(temporaryPath, staging)) {
        SD.remove(temporaryPath.c_str());
        return false;
    }

    if (newProject) {
        if (SD.exists(mainPath.c_str()) ||
            !SD.rename(temporaryPath.c_str(), mainPath.c_str())) {
            SD.remove(temporaryPath.c_str());
            return false;
        }
        // Keep the verified checksum, but leave residentIndex invalid until
        // the journal commits both files. A failed snapshot must stay dirty.
        if (deferPublication) residentHash = header.payloadCrc32;
        else GroovePuterPlatform::clearMaterialPublication(proj, pageIndex);
        return true;
    }

    if (!commitTemporaryPage(mainPath, temporaryPath, oldBackupPath)) {
        return false;
    }

    // A whole-page save establishes mainPath as authoritative; clear dual-generation
    // publication so legacy page files are loaded.
    removeIfExists(slotPathFor(proj, pageIndex, GroovePuterMaterial::PublicationSlot::SlotA));
    removeIfExists(slotPathFor(proj, pageIndex, GroovePuterMaterial::PublicationSlot::SlotB));
    GroovePuterPlatform::clearMaterialPublication(proj, pageIndex);

    activePageIndexStorage() = pageIndex;
    residentIndex = pageIndex;
    residentHash = header.payloadCrc32;
    return true;
}

bool PatternPagingService::readPageMaterialDescriptors(int pageIndex, PageMaterialDescriptors& out) {
    if (!validPageIndex(pageIndex)) return false;
    PageMaterialDescriptors candidate{};
    if (!readPageCandidate(pageIndex, [&](const std::string& path, uint32_t* generation) {
            return readAndValidatePageData(path, nullptr, &candidate, generation);
        })) return false;
    out = candidate;
    return true;
}

bool PatternPagingService::preparePage(int pageIndex, uint32_t& ticket) {
    ticket = 0;
    invalidateStagedPage();
    if (!validPageIndex(pageIndex)) return false;
    Scene& staging = sceneTransactionScratch();
    if (!readPageCandidate(pageIndex, [&](const std::string& path, uint32_t* generation) {
            return readAndValidatePage(path, staging, generation);
        })) return false;
    stagedScene = &staging;
    stagedIndex = pageIndex;
    stagedHash = makeHeader(staging).payloadCrc32;
    if (++nextTicket == 0) ++nextTicket;
    ticket = nextTicket;
    stagedTicket.store(ticket, std::memory_order_release);
    return true;
}

void PatternPagingService::invalidateStagedPage() {
    stagedTicket.store(0, std::memory_order_release);
}

void PatternPagingService::invalidateResidentPage() {
    invalidateStagedPage();
    residentIndex = -1;
}

bool PatternPagingService::stagedPageCurrent(uint32_t ticket) {
    return ticket && stagedTicket.load(std::memory_order_acquire) == ticket;
}

const Scene* PatternPagingService::stagedPage(uint32_t ticket) {
    return stagedPageCurrent(ticket) ? stagedScene : nullptr;
}

bool PatternPagingService::residentPageUnchanged(int pageIndex, const Scene& scene) {
    return residentIndex == pageIndex && activePageIndexStorage() == pageIndex &&
           makeHeader(scene).payloadCrc32 == residentHash;
}

bool PatternPagingService::publishStagedPageRam(uint32_t ticket, Scene& scene) {
    if (!stagedPageCurrent(ticket)) return false;
    const Scene& staging = *stagedScene;
    if (&scene != &staging) {
        std::memcpy(scene.synthABanks, staging.synthABanks, sizeof(scene.synthABanks));
        std::memcpy(scene.synthBBanks, staging.synthBBanks, sizeof(scene.synthBBanks));
        std::memcpy(scene.drumBanks, staging.drumBanks, sizeof(scene.drumBanks));
        std::memcpy(scene.materialSlots, staging.materialSlots, sizeof(scene.materialSlots));
    }
    activePageIndexStorage() = stagedIndex;
    residentIndex = stagedIndex;
    residentHash = stagedHash;
    invalidateStagedPage();
    return true;
}

bool PatternPagingService::loadPage(int pageIndex, Scene& scene, bool publishPageIndex) {
    uint32_t ticket = 0;
    if (!preparePage(pageIndex, ticket)) return false;
    if (publishPageIndex) return publishStagedPageRam(ticket, scene);
    const Scene& staging = *stagedScene;
    if (&scene != &staging) {
        std::memcpy(scene.synthABanks, staging.synthABanks, sizeof(scene.synthABanks));
        std::memcpy(scene.synthBBanks, staging.synthBBanks, sizeof(scene.synthBBanks));
        std::memcpy(scene.drumBanks, staging.drumBanks, sizeof(scene.drumBanks));
        std::memcpy(scene.materialSlots, staging.materialSlots, sizeof(scene.materialSlots));
    }
    invalidateResidentPage();
    return true;
}

bool PatternPagingService::commitPageCandidate(
    int pageIndex,
    Scene& scene,
    int voice,
    int bank,
    int pattern,
    const SynthPattern* candidatePattern,
    GroovePuterMaterial::MaterialKind candidateKind,
    GroovePuterMaterial::MaterialId candidateId,
    bool publishResident) {
    invalidateResidentPage();
    if (!validPageIndex(pageIndex) || !ensureDirectory()) return false;
    if (voice < 0 || voice >= Scene::kMaterialVoices) return false;
    if (bank < 0 || bank >= kBankCount) return false;
    if (pattern < 0 || pattern >= Bank<SynthPattern>::kPatterns) return false;

    const std::string& proj = activeProjectNameStorage();
    const uint32_t currentGen = activeStorageGeneration(pageIndex);
    const auto activeSlot = activePublicationSlot(pageIndex);
    const auto targetSlot = (activeSlot == GroovePuterMaterial::PublicationSlot::SlotA)
        ? GroovePuterMaterial::PublicationSlot::SlotB
        : GroovePuterMaterial::PublicationSlot::SlotA;
    const uint32_t nextGen = currentGen + 1;

    // Prepare candidate descriptors
    const size_t slotOffset = static_cast<size_t>(bank * Bank<SynthPattern>::kPatterns + pattern);
    const size_t flatIndex = static_cast<size_t>(voice) * Scene::kMaterialSlotsPerVoice + slotOffset;

    uint8_t kinds[kMaterialSlotCount]{};
    GroovePuterMaterial::MaterialId ids[kMaterialSlotCount]{};
    collectMaterialKinds(scene, kinds);
    collectMaterialIds(scene, ids);

    if (!candidateId.valid()) {
        candidateId = allocateMaterialId();
        if (!candidateId.valid()) return false;
    }
    kinds[flatIndex] = static_cast<uint8_t>(candidateKind);
    ids[flatIndex] = candidateId;

    // Stream CRC32
    uint32_t crc = kCrcInitial;
    for (int b = 0; b < kBankCount; ++b) {
        for (int p = 0; p < Bank<SynthPattern>::kPatterns; ++p) {
            const SynthPattern& pat = (voice == 0 && b == bank && p == pattern && candidatePattern)
                ? *candidatePattern
                : scene.synthABanks[b].patterns[p];
            crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(&pat), sizeof(SynthPattern));
        }
    }
    for (int b = 0; b < kBankCount; ++b) {
        for (int p = 0; p < Bank<SynthPattern>::kPatterns; ++p) {
            const SynthPattern& pat = (voice == 1 && b == bank && p == pattern && candidatePattern)
                ? *candidatePattern
                : scene.synthBBanks[b].patterns[p];
            crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(&pat), sizeof(SynthPattern));
        }
    }
    crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(scene.drumBanks), sizeof(scene.drumBanks));
    crc = crc32Update(crc, kinds, sizeof(kinds));
    crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(ids), sizeof(ids));

    PageFileHeader header{};
    std::memcpy(header.magic, kMagic, sizeof(kMagic));
    header.version = kDualGenFormatVersion;
    header.headerSize = static_cast<uint16_t>(sizeof(PageFileHeaderV6));
    header.payloadSize = payloadSize();
    header.payloadCrc32 = finalizeCrc(crc);
    header.layoutFingerprint = layoutFingerprint();
    header.synthABytes = sizeof(scene.synthABanks);
    header.synthBBytes = sizeof(scene.synthBBanks);
    header.drumBytes = sizeof(scene.drumBanks);
    header.materialKindBytes = static_cast<uint32_t>(kMaterialKindsSize);
    header.materialIdBytes = static_cast<uint32_t>(kMaterialIdsSize);
    header.storageGeneration = nextGen;

    if (!ensureProjectDirectory(proj)) {
        LOG_PLATFORM_DEBUG("[commitPageCandidate] ensureProjectDirectory(%s) FAILED\n", proj.c_str());
        return false;
    }

    const std::string targetPath = slotPathFor(proj, pageIndex, targetSlot);
    removeIfExists(targetPath);
    File file = SD.open(targetPath.c_str(), FILE_WRITE);
    if (!file) {
        LOG_PLATFORM_DEBUG("[commitPageCandidate] SD.open(%s, FILE_WRITE) FAILED\n", targetPath.c_str());
        return false;
    }

    bool wrote = writeAll(file, &header, sizeof(header));
    for (int b = 0; b < kBankCount; ++b) {
        for (int p = 0; p < Bank<SynthPattern>::kPatterns; ++p) {
            const SynthPattern& pat = (voice == 0 && b == bank && p == pattern && candidatePattern)
                ? *candidatePattern
                : scene.synthABanks[b].patterns[p];
            wrote = wrote && writeAll(file, &pat, sizeof(SynthPattern));
        }
    }
    for (int b = 0; b < kBankCount; ++b) {
        for (int p = 0; p < Bank<SynthPattern>::kPatterns; ++p) {
            const SynthPattern& pat = (voice == 1 && b == bank && p == pattern && candidatePattern)
                ? *candidatePattern
                : scene.synthBBanks[b].patterns[p];
            wrote = wrote && writeAll(file, &pat, sizeof(SynthPattern));
        }
    }
    wrote = wrote && writeAll(file, scene.drumBanks, sizeof(scene.drumBanks));
    wrote = wrote && writeAll(file, kinds, sizeof(kinds));
    wrote = wrote && writeAll(file, ids, sizeof(ids));

    file.flush();
    file.close();
    if (!wrote) {
        LOG_PLATFORM_DEBUG("[commitPageCandidate] writeAll FAILED path=%s\n", targetPath.c_str());
        removeIfExists(targetPath);
        return false;
    }

    // Readback verification
    Scene& staging = sceneTransactionScratch();
    uint32_t verifiedGen = 0;
    if (!readAndValidatePage(targetPath, staging, &verifiedGen) ||
        verifiedGen != nextGen) {
        LOG_PLATFORM_DEBUG("[commitPageCandidate] readAndValidatePage FAILED path=%s verifiedGen=%u expectedGen=%u\n",
                  targetPath.c_str(), verifiedGen, nextGen);
        removeIfExists(targetPath);
        return false;
    }
    if (candidatePattern) {
        const SynthPattern& stagedPat = (voice == 0)
            ? staging.synthABanks[bank].patterns[pattern]
            : staging.synthBBanks[bank].patterns[pattern];
        if (std::memcmp(&stagedPat, candidatePattern, sizeof(SynthPattern)) != 0) {
            LOG_PLATFORM_DEBUG("[commitPageCandidate] candidatePattern compare FAILED path=%s\n", targetPath.c_str());
            removeIfExists(targetPath);
            return false;
        }
    }
    if (staging.materialSlots[voice][slotOffset].kind != candidateKind ||
        staging.materialSlots[voice][slotOffset].id != candidateId) {
        LOG_PLATFORM_DEBUG("[commitPageCandidate] descriptor compare FAILED path=%s\n", targetPath.c_str());
        removeIfExists(targetPath);
        return false;
    }

    // Atomic NVS publication record commit
    GroovePuterMaterial::MaterialPublicationRecord pubRecord{};
    pubRecord.magic = GroovePuterMaterial::kPublicationMagic;
    pubRecord.schema = GroovePuterMaterial::kPublicationSchema;
    pubRecord.slot = static_cast<uint8_t>(targetSlot);
    pubRecord.pageIndex = static_cast<uint8_t>(pageIndex);
    pubRecord.storageGeneration = nextGen;
    pubRecord.checksum = GroovePuterMaterial::checksumPublicationRecord(pubRecord);

    if (!GroovePuterPlatform::saveMaterialPublication(proj, pageIndex, pubRecord)) {
        LOG_PLATFORM_DEBUG("[commitPageCandidate] saveMaterialPublication FAILED proj=%s page=%d slot=%d gen=%u\n",
                  proj.c_str(), pageIndex, static_cast<int>(targetSlot), nextGen);
        removeIfExists(targetPath);
        return false;
    }
    LOG_PLATFORM_DEBUG("[commitPageCandidate] OK proj=%s page=%d slot=%d gen=%u\n",
              proj.c_str(), pageIndex, static_cast<int>(targetSlot), nextGen);

    if (publishResident) {
        publishPageCandidateRam(pageIndex, scene, voice, bank, pattern,
                                candidatePattern, candidateKind, candidateId);
    }
    return true;
}

void PatternPagingService::publishPageCandidateRam(
    int pageIndex, Scene& scene, int voice, int bank, int pattern,
    const SynthPattern* candidatePattern,
    GroovePuterMaterial::MaterialKind candidateKind,
    GroovePuterMaterial::MaterialId candidateId) {
    invalidateResidentPage();
    const size_t slotOffset = static_cast<size_t>(
        bank * Bank<SynthPattern>::kPatterns + pattern);
    if (candidatePattern) {
        if (voice == 0) {
            scene.synthABanks[bank].patterns[pattern] = *candidatePattern;
        } else {
            scene.synthBBanks[bank].patterns[pattern] = *candidatePattern;
        }
    }
    scene.materialSlots[voice][slotOffset].kind = candidateKind;
    scene.materialSlots[voice][slotOffset].id = candidateId;
    activePageIndexStorage() = pageIndex;
}

bool PatternPagingService::commitPatternCandidate(
    int pageIndex,
    Scene& scene,
    int voice,
    int bank,
    int pattern,
    const SynthPattern& candidatePattern) {
    const size_t slotOffset = static_cast<size_t>(bank * Bank<SynthPattern>::kPatterns + pattern);
    GroovePuterMaterial::MaterialId candidateId = scene.materialSlots[voice][slotOffset].id;
    if (!candidateId.valid()) {
        candidateId = allocateMaterialId();
        if (!candidateId.valid()) return false;
    }
    return commitPageCandidate(pageIndex, scene, voice, bank, pattern,
                               &candidatePattern,
                               GroovePuterMaterial::MaterialKind::Pattern,
                               candidateId);
}

bool PatternPagingService::commitMelodyDescriptor(
    int pageIndex,
    Scene& scene,
    int voice,
    int bank,
    int pattern,
    GroovePuterMaterial::MaterialId candidateId) {
    return commitPageCandidate(pageIndex, scene, voice, bank, pattern,
                               nullptr,
                               GroovePuterMaterial::MaterialKind::Melody,
                               candidateId);
}

SongHarmonicStorageStatus PatternPagingService::saveSongHarmonicState(
    const GroovePuterHarmony::SongHarmonicState& state, bool replaceExisting) {
    using namespace GroovePuterHarmony;
    if (!validSongHarmonicState(state)) {
        return SongHarmonicStorageStatus::InvalidData;
    }
    const auto* anchor = songHarmonicAnchor(state);
    if (anchor == nullptr) return SongHarmonicStorageStatus::InvalidData;
    const auto keyStatus = validSongHarmonicStorageKey(
        state.songSlot, state.startPosition, anchor->materialId,
        anchor->version);
    if (!keyStatus || !stateHasSongHarmonicStorageKey(
                          state, anchor->materialId, anchor->version)) {
        return SongHarmonicStorageStatus::InvalidData;
    }
    if (!ensureDirectory()) return SongHarmonicStorageStatus::IoError;

    uint8_t encoded[kMaxSongHarmonicStateBytes]{};
    uint8_t scratch[kMaxSongHarmonicStateBytes]{};
    size_t encodedSize = 0;
    const auto encodedStatus = encodeSongHarmonicState(
        state, encoded, sizeof(encoded), encodedSize);
    if (encodedStatus != SongHarmonicCodecStatus::Ok) {
        return codecStorageStatus(encodedStatus);
    }

    const std::string path = songHarmonicPathFor(
        activeProjectNameStorage(), state.songSlot, state.startPosition,
        anchor->materialId, anchor->version);
    const std::string temporaryPath = path + ".tmp";
    if (SD.exists(path.c_str())) {
        size_t existingSize = 0;
        if (!readSongHarmonicFile(path, scratch, existingSize)) {
            return SongHarmonicStorageStatus::Corrupt;
        }
        if (existingSize == encodedSize &&
                       std::memcmp(scratch, encoded, encodedSize) == 0
                   ) return SongHarmonicStorageStatus::Ok;
        if (!replaceExisting) return SongHarmonicStorageStatus::InvalidInput;
    }
    if (!removeIfExists(temporaryPath)) return SongHarmonicStorageStatus::IoError;

    File file = SD.open(temporaryPath.c_str(), FILE_WRITE);
    if (!file) return SongHarmonicStorageStatus::IoError;
    const bool wrote = file.write(encoded, encodedSize) == encodedSize;
    file.flush();
    file.close();
    if (!wrote) {
        removeIfExists(temporaryPath);
        return SongHarmonicStorageStatus::IoError;
    }

    size_t readbackSize = 0;
    SongHarmonicState verified{};
    if (!readSongHarmonicFile(temporaryPath, scratch, readbackSize) ||
        readbackSize != encodedSize ||
        std::memcmp(scratch, encoded, encodedSize) != 0) {
        removeIfExists(temporaryPath);
        return SongHarmonicStorageStatus::Corrupt;
    }
    const auto decodeStatus = decodeSongHarmonicState(
        scratch, readbackSize, verified);
    if (decodeStatus != SongHarmonicCodecStatus::Ok ||
        !validSongHarmonicState(verified) ||
        !stateHasSongHarmonicStorageKey(verified, anchor->materialId,
                                        anchor->version)) {
        removeIfExists(temporaryPath);
        return decodeStatus == SongHarmonicCodecStatus::Ok
                   ? SongHarmonicStorageStatus::InvalidData
                   : codecStorageStatus(decodeStatus);
    }
    const std::string backupPath = path + ".bak";
    const bool hadOld = SD.exists(path.c_str());
    if (hadOld && (!removeIfExists(backupPath) ||
                   !SD.rename(path.c_str(), backupPath.c_str()))) {
        removeIfExists(temporaryPath);
        return SongHarmonicStorageStatus::IoError;
    }
    if (!SD.rename(temporaryPath.c_str(), path.c_str())) {
        removeIfExists(temporaryPath);
        if (hadOld) SD.rename(backupPath.c_str(), path.c_str());
        return SongHarmonicStorageStatus::IoError;
    }
    if (hadOld && !removeIfExists(backupPath)) {
        removeIfExists(path);
        SD.rename(backupPath.c_str(), path.c_str());
        return SongHarmonicStorageStatus::IoError;
    }
    return SongHarmonicStorageStatus::Ok;
}

SongHarmonicStorageStatus PatternPagingService::loadSongHarmonicState(
    uint8_t songSlot, uint8_t startPosition,
    const GroovePuterHarmony::SongHarmonicParticipant* currentParticipants,
    uint8_t currentParticipantCount,
    GroovePuterHarmony::SongHarmonicState& out) {
    using namespace GroovePuterHarmony;
    if (songSlot >= 2 || startPosition >= 128 || currentParticipants == nullptr ||
        currentParticipantCount == 0 ||
        currentParticipantCount > kMaxSongHarmonyParticipants) {
        return SongHarmonicStorageStatus::InvalidInput;
    }
    const SongHarmonicParticipant* anchor = nullptr;
    for (uint8_t i = 0; i < currentParticipantCount; ++i) {
        if (currentParticipants[i].track == 0 &&
            currentParticipants[i].songPosition == startPosition) {
            anchor = &currentParticipants[i];
            break;
        }
    }
    if (anchor == nullptr ||
        !validSongHarmonicStorageKey(songSlot, startPosition,
                                     anchor->materialId, anchor->version)) {
        return SongHarmonicStorageStatus::InvalidInput;
    }
    if (!ensureDirectory()) return SongHarmonicStorageStatus::IoError;
    const std::string path = songHarmonicPathFor(
        activeProjectNameStorage(), songSlot, startPosition,
        anchor->materialId, anchor->version);
    if (!SD.exists(path.c_str())) return SongHarmonicStorageStatus::NotFound;

    uint8_t bytes[kMaxSongHarmonicStateBytes]{};
    size_t size = 0;
    if (!readSongHarmonicFile(path, bytes, size)) {
        return SongHarmonicStorageStatus::Corrupt;
    }
    SongHarmonicState decoded{};
    const auto decodeStatus = decodeSongHarmonicState(bytes, size, decoded);
    if (decodeStatus != SongHarmonicCodecStatus::Ok) {
        return codecStorageStatus(decodeStatus);
    }
    if (!validSongHarmonicState(decoded) || decoded.songSlot != songSlot ||
        decoded.startPosition != startPosition ||
        !stateHasSongHarmonicStorageKey(decoded, anchor->materialId,
                                        anchor->version) ||
        !songHarmonicParticipantsMatch(decoded, currentParticipants,
                                       currentParticipantCount)) {
        return SongHarmonicStorageStatus::InvalidData;
    }
    out = decoded;
    return SongHarmonicStorageStatus::Ok;
}

SongHarmonicStorageStatus PatternPagingService::removeSongHarmonicState(
    uint8_t songSlot, uint8_t startPosition,
    GroovePuterMaterial::MaterialId anchorMaterialId,
    GroovePuterMaterial::MaterialVersionToken anchorVersion) {
    if (!validSongHarmonicStorageKey(songSlot, startPosition,
                                     anchorMaterialId, anchorVersion)) {
        return SongHarmonicStorageStatus::InvalidInput;
    }
    if (!ensureDirectory()) return SongHarmonicStorageStatus::IoError;
    const std::string path = songHarmonicPathFor(
        activeProjectNameStorage(), songSlot, startPosition,
        anchorMaterialId, anchorVersion);
    const std::string temporaryPath = path + ".tmp";
    const bool existed = SD.exists(path.c_str());
    if (!removeIfExists(path) || !removeIfExists(temporaryPath)) {
        return SongHarmonicStorageStatus::IoError;
    }
    return existed ? SongHarmonicStorageStatus::Ok
                   : SongHarmonicStorageStatus::NotFound;
}


bool PatternPagingService::restoreBackup(int pageIndex) {
    if (pageRecoveryBlocked) return false;
    invalidateResidentPage();
    if (!validPageIndex(pageIndex)) return false;
    const std::string mainPath = pagePath(pageIndex);
    const std::string oldBackupPath = backupPath(pageIndex);
    Scene& staging = sceneTransactionScratch();
    if (!readAndValidatePage(oldBackupPath, staging)) return false;
    if (!removeIfExists(mainPath)) return false;
    return SD.rename(oldBackupPath.c_str(), mainPath.c_str());
}

void PatternPagingService::initializeEmptyPage(Scene& scene) {
    for (int bank = 0; bank < kBankCount; ++bank) {
        scene.synthABanks[bank] = Bank<SynthPattern>{};
        scene.synthBBanks[bank] = Bank<SynthPattern>{};
        scene.drumBanks[bank] = Bank<DrumPatternSet>{};
    }
    resetMaterialMetadata(scene);
}

bool PatternPagingService::pageExists(int pageIndex) {
    if (!validPageIndex(pageIndex)) return false;
    return SD.exists(pagePath(pageIndex).c_str()) ||
           SD.exists(backupPath(pageIndex).c_str()) ||
           SD.exists(slotPath(pageIndex, GroovePuterMaterial::PublicationSlot::SlotA).c_str()) ||
           SD.exists(slotPath(pageIndex, GroovePuterMaterial::PublicationSlot::SlotB).c_str());
}

bool PatternPagingService::removePage(int pageIndex) {
    if (pageRecoveryBlocked) return false;
    invalidateResidentPage();
    if (!validPageIndex(pageIndex)) return false;
    const std::string mainPath = pagePath(pageIndex);
    const std::string temporaryPath = tempPath(pageIndex);
    const std::string oldBackupPath = backupPath(pageIndex);
    const std::string pathA = slotPath(pageIndex, GroovePuterMaterial::PublicationSlot::SlotA);
    const std::string pathB = slotPath(pageIndex, GroovePuterMaterial::PublicationSlot::SlotB);

    bool removedAny = false;
    if (SD.exists(mainPath.c_str())) {
        removedAny = SD.remove(mainPath.c_str()) || removedAny;
    }
    if (SD.exists(temporaryPath.c_str())) {
        removedAny = SD.remove(temporaryPath.c_str()) || removedAny;
    }
    if (SD.exists(oldBackupPath.c_str())) {
        removedAny = SD.remove(oldBackupPath.c_str()) || removedAny;
    }
    if (SD.exists(pathA.c_str())) {
        removedAny = SD.remove(pathA.c_str()) || removedAny;
    }
    if (SD.exists(pathB.c_str())) {
        removedAny = SD.remove(pathB.c_str()) || removedAny;
    }
    GroovePuterPlatform::clearMaterialPublication(activeProjectNameStorage(), pageIndex);
    return removedAny;
}

bool PatternPagingService::copyProjectPages(
    const std::string& sourceProject,
    const std::string& targetProject) {
    invalidateResidentPage();
    const std::string source = normalizeProjectName(sourceProject);
    const std::string target = normalizeProjectName(targetProject);
    if (source == target) return true;
    if (SceneStorage::sameSceneName(source, target)) return false;
    if (!ensureProjectDirectory(source) || !ensureProjectDirectory(target)) {
        return false;
    }

    uint32_t sourceHighWater = 0;
    uint32_t targetHighWater = 0;
    if (!loadIdentityHighWater(source, sourceHighWater) ||
        !loadIdentityHighWater(target, targetHighWater)) {
        return false;
    }
    if (!clearProjectPagesFor(target)) return false;

    for (int page = 0; page < kMaxPages; ++page) {
        GP_PROGRESS(FileOp, GroovePuterCrash::FileOpSite::CopyPages);
        const std::string sourceMain = pagePathFor(source, page);
        const std::string targetMain = pagePathFor(target, page);
        if (SD.exists(sourceMain.c_str()) &&
            !copyFile(sourceMain, targetMain)) {
            clearProjectPagesFor(target);
            return false;
        }
        if (SD.exists((sourceMain + ".bak").c_str()) &&
            !copyFile(sourceMain + ".bak", targetMain + ".bak")) {
            clearProjectPagesFor(target);
            return false;
        }
        const std::string sourceA = slotPathFor(source, page, GroovePuterMaterial::PublicationSlot::SlotA);
        const std::string targetA = slotPathFor(target, page, GroovePuterMaterial::PublicationSlot::SlotA);
        if (SD.exists(sourceA.c_str()) && !copyFile(sourceA, targetA)) {
            clearProjectPagesFor(target);
            return false;
        }
        const std::string sourceB = slotPathFor(source, page, GroovePuterMaterial::PublicationSlot::SlotB);
        const std::string targetB = slotPathFor(target, page, GroovePuterMaterial::PublicationSlot::SlotB);
        if (SD.exists(sourceB.c_str()) && !copyFile(sourceB, targetB)) {
            clearProjectPagesFor(target);
            return false;
        }
        GroovePuterMaterial::MaterialPublicationRecord pub{};
        if (GroovePuterPlatform::loadMaterialPublication(source, page, pub)) {
            if (!GroovePuterPlatform::saveMaterialPublication(target, page, pub)) {
                clearProjectPagesFor(target);
                return false;
            }
        }
    }
    if (!copySongHarmonicFiles(source, target)) {
        clearProjectPagesFor(target);
        return false;
    }

    if (!copyProjectMelodies(source, target)) {
        clearProjectPagesFor(target);
        return false;
    }

    const uint32_t copiedHighWater =
        sourceHighWater > targetHighWater ? sourceHighWater : targetHighWater;
    if (copiedHighWater != 0 &&
        !writeIdentityHighWater(target, copiedHighWater)) {
        clearProjectPagesFor(target);
        return false;
    }
    return true;
}

bool PatternPagingService::projectSidecarsExist(const std::string& projectName) {
    const auto hasEntries = [](const std::string& path) {
        File directory = SD.open(path.c_str(), FILE_READ);
        if (!directory) return SD.exists(path.c_str());
        if (!directory.isDirectory()) return true;
        return static_cast<bool>(directory.openNextFile());
    };
#if defined(ARDUINO)
    // FAT resolves the project directory case-insensitively.
    return hasEntries(projectDirectoryFor(projectName)) ||
           hasEntries(std::string(kProjectRootDirectory) + "/" + projectName);
#else
    // SDL filesystems can be case-sensitive. Use FAT's admission policy.
    const auto anyNamedSidecar = [&](const char* root, const std::string& name) {
        File directory = SD.open(root, FILE_READ);
        for (File entry = directory.openNextFile(); entry; entry = directory.openNextFile()) {
            const std::string entryName = entry.name();
            if (entryName.size() != name.size() ||
                !std::equal(entryName.begin(), entryName.end(), name.begin(),
                            [](unsigned char a, unsigned char b) {
                                return std::tolower(a) == std::tolower(b);
                            })) continue;
            if (hasEntries(std::string(root) + "/" + entryName)) return true;
        }
        return false;
    };
    return anyNamedSidecar(kPatternRootDirectory, encodeProjectName(projectName)) ||
           anyNamedSidecar(kProjectRootDirectory, projectName);
#endif
}

namespace {
using Phase = SceneStorage::ClearPhase;

bool removeEmptyDirectory(const std::string& path) {
#if defined(ARDUINO)
    return SD.rmdir(path.c_str());
#else
    return SD.remove(path.c_str());
#endif
}

// Only the files that Clear owns move. In particular, material_id.meta and
// its recovery siblings must survive even a successful clear.
bool moveClearFile(const std::string& live, const std::string& held, Phase phase) {
    const bool stage = phase == Phase::Stage;
    const auto& from = stage ? live : held;
    const auto& to = stage ? held : live;
    if (!SD.exists(from.c_str())) return true;
    if (phase == Phase::Retire) return SD.remove(from.c_str());
    return !SD.exists(to.c_str()) && SD.rename(from.c_str(), to.c_str());
}

bool moveClearSidecars(const std::string& live, const std::string& held,
                       Phase phase, bool melodies) {
    const auto& from = phase == Phase::Stage ? live : held;
    if (!SD.exists(from.c_str())) return true;
    File directory = SD.open(from.c_str(), FILE_READ);
    if (!directory || !directory.isDirectory()) return false;
    if (melodies && phase == Phase::Stage && !SD.mkdir(held.c_str())) return false;
    for (File entry = directory.openNextFile(); entry; entry = directory.openNextFile()) {
        GP_PROGRESS(FileOp, GroovePuterCrash::FileOpSite::ClearMelody);
        std::string leaf = entry.name();
        leaf = leaf.substr(leaf.find_last_of('/') + 1);
        const bool nested = entry.isDirectory();
        entry.close();
        if (!melodies && leaf.compare(0, 4, "hgs_") != 0) continue;
        if (nested || !moveClearFile(live + "/" + leaf, held + "/" + leaf, phase)) return false;
    }
    directory.close();
    return !melodies || phase == Phase::Stage || removeEmptyDirectory(held);
}

bool moveClearPages(const std::string& project, const std::string& held, Phase phase,
                    int onlyPage = -1) {
    const auto live = projectDirectoryFor(project);
    for (int page = 0; page < kMaxPages; ++page) {
        if (onlyPage >= 0 && page != onlyPage) continue;
        GP_PROGRESS(FileOp, GroovePuterCrash::FileOpSite::ClearPages);
        const auto move = [&](const std::string& path) {
            return moveClearFile(path, held + path.substr(live.size()), phase);
        };
        using Slot = GroovePuterMaterial::PublicationSlot;
        const auto path = pagePathFor(project, page);
        if (!move(path) || !move(path + ".tmp") || !move(path + ".bak") ||
            !move(slotPathFor(project, page, Slot::SlotA)) ||
            !move(slotPathFor(project, page, Slot::SlotB))) return false;
    }
    if (onlyPage >= 0) return true;
    return moveClearSidecars(live, held, phase, false) &&
           moveClearSidecars(melodyDirectoryFor(project), held + "/melody", phase, true);
}

// Directory renames on the same card are the phase boundaries. Before
// "writing", a live file may still be the original. During "writing", only
// candidate files can have live names. After "done", never restore old data.
struct ClearJournal {
    explicit ClearJournal(const std::string& name)
        : project(name), base(projectDirectoryFor(name) + "/clear."),
          holding(base + "hold"), writing(base + "writing"), done(base + "done") {}

    // A legacy marker with no trailer denotes Clear. A Save trailer carries
    // the only page that may be discarded, or kMaxPages for a full Save As.
    static constexpr int kClear = -1;
    static constexpr int kAll = kMaxPages;
    // The next kMaxPages scoped values denote an autosave. A restart must
    // discard only the candidate .auto.json, never the explicit Save.
    static constexpr int kRecovery = kAll + 1;
    static_assert(kRecovery + kMaxPages - 1 <= 0xff, "Save scope must fit in the journal trailer");
    static constexpr int pageFor(int scope) {
        if (scope == kAll) return -1;
        return scope >= kRecovery ? scope - kRecovery : scope;
    }
    bool readMarker(const std::string& folder, int& scope) const {
        File marker = SD.open((folder + "/owner").c_str(), FILE_READ);
        if (!marker || project.empty()) return false;
        for (unsigned char ch : project) {
            if (marker.read() != ch) return false;
        }
        scope = kClear;
        if (marker.size() == project.size()) return true;
        if (marker.size() != project.size() + 3 || marker.read() != 0) return false;
        scope = marker.read();
        return scope >= 0 && scope < kRecovery + kMaxPages && marker.read() == (scope ^ 0xff);
    }

    // Save As also replaces the NVS pointers to dual-generation page files.
    // Snapshot their checked records *before* starting the destructive phase.
    bool savePublications() const {
        File file = SD.open((holding + "/pub").c_str(), FILE_WRITE);
        if (!file) return false;
        for (int i = 0; i < kMaxPages; ++i) {
            GroovePuterMaterial::MaterialPublicationRecord pub{};
            if (GroovePuterPlatform::loadMaterialPublication(project, i, pub) &&
                !writeAll(file, &pub, sizeof(pub))) return false;
        }
        file.flush();
        return true;
    }

    bool restorePublications() const {
        File file = SD.open((writing + "/pub").c_str(), FILE_READ);
        if (!file) return false;
        GroovePuterMaterial::MaterialPublicationRecord pub{};
        const auto bytes = file.size();
        if (bytes % sizeof(pub) || bytes > kMaxPages * sizeof(pub)) return false;
        for (size_t pos = 0; pos < bytes; pos += sizeof(pub)) {
            if (!readAll(file, &pub, sizeof(pub)) || pub.pageIndex >= kMaxPages ||
                !GroovePuterPlatform::saveMaterialPublication(project, pub.pageIndex, pub))
                return false;
        }
        return true;
    }

    bool beginWrite(int scope = kClear) const {
        if (scope == kAll && !savePublications()) return false;
        File marker = SD.open((holding + "/owner").c_str(), FILE_WRITE);
        if (!marker) return false;
        if (marker.print(project.c_str()) != project.size()) return false;
        if (scope != kClear) {
            const uint8_t trailer[] = {0, static_cast<uint8_t>(scope),
                                      static_cast<uint8_t>(scope ^ 0xff)};
            if (!writeAll(marker, trailer, sizeof(trailer))) return false;
        }
        marker.close();
        int recorded;
        return readMarker(holding, recorded) && recorded == scope &&
               SD.rename(holding.c_str(), writing.c_str());
    }

    bool recover(SceneStorage& storage) const {
        const bool saved = SD.exists(done.c_str());
        int scope = kClear;
        if (SD.exists(writing.c_str())) {
            if (saved || SD.exists(holding.c_str()) || !readMarker(writing, scope)) return false;
            if (!storage.clearSceneFiles(Phase::DiscardNew, scope >= kRecovery)) return false;
            if (scope == kAll) {
                if (!clearProjectPagesFor(project) || !restorePublications()) return false;
            } else {
                const auto page = pagePathFor(project, scope == kClear ? 0 : pageFor(scope));
                if (!removeIfExists(page) || !removeIfExists(page + ".tmp")) return false;
            }
            if (!SD.rename(writing.c_str(), holding.c_str())) return false;
        }
        if (saved && SD.exists(holding.c_str())) return false;
        const auto& folder = saved ? done : holding;
        if (!SD.exists(folder.c_str())) return true;
        // A crash while staging may leave an incomplete marker. Restoration
        // then examines every held file but never discards a live file.
        int recorded;
        if (readMarker(folder, recorded)) scope = recorded;
        const Phase phase = saved ? Phase::Retire : Phase::Restore;
        const int page = pageFor(scope);
        if (saved && page >= 0) {
            const auto live = pagePathFor(project, page);
            const auto prior = folder + live.substr(projectDirectoryFor(project).size());
            if (SD.exists(prior.c_str()) && !SD.exists((live + ".bak").c_str()) &&
                !SD.rename(prior.c_str(), (live + ".bak").c_str())) return false;
        }
        const auto scenePhase = saved && page >= 0 ? Phase::RetireSave : phase;
        return storage.clearSceneFiles(scenePhase, scope >= kRecovery) &&
               moveClearPages(project, folder, phase, page) &&
               removeIfExists(folder + "/pub") && removeIfExists(folder + "/owner") && removeEmptyDirectory(folder);
    }

    const std::string project, base, holding, writing, done;
};

// Save As spans two namespaces. A boot that still selects the source must
// also find the destination's journal. Publish its checked name before moving
// any files. A torn temporary file therefore owns nothing.
constexpr char kPendingCopy[] = GROOVEPUTER_DATA_ROOT "/save-as.pending";
constexpr char kPendingTemp[] = GROOVEPUTER_DATA_ROOT "/save-as.tmp";

struct CopyIntent {
    std::string source, target;
    bool fresh = false, first = false;
};

bool readCopyIntent(CopyIntent& intent) {
    File file = SD.open(kPendingCopy, FILE_READ);
    if (!file) return false;
    const auto size = file.size();
    if (size < sizeof(uint32_t) + 4 || size > sizeof(uint32_t) + 2 + 2 * 255) return false;
    uint32_t expected = 0;
    std::string record(size - sizeof(expected), '\0');
    if (!readAll(file, &expected, sizeof(expected)) ||
        !readAll(file, &record[0], record.size()) ||
        finalizeCrc(crc32Update(kCrcInitial, reinterpret_cast<const uint8_t*>(record.data()),
                                record.size())) != expected) return false;
    // Older destination-only intents cannot prove which selection authorizes
    // rollback. Leave them untouched rather than guessing the source.
    const auto split = record.find('\0', 1);
    if ((record[0] & 0xfc) != 0x40 || split == std::string::npos) return false;
    intent.fresh = record[0] & 1;
    intent.first = record[0] & 2;
    intent.source = record.substr(1, split - 1);
    intent.target = record.substr(split + 1);
    const auto valid = [](const std::string& name) {
        return !name.empty() && name.size() <= 255 && name != "." && name != ".." &&
               name.find_first_of("/\\") == std::string::npos &&
               name.find('\0') == std::string::npos;
    };
    return valid(intent.source) && valid(intent.target) &&
           !SceneStorage::sameSceneName(intent.source, intent.target);
}

bool beginCopy(const SceneStorage& storage, const std::string& source,
               const std::string& target, bool fresh) {
    if (SD.exists(kPendingCopy) || !removeIfExists(kPendingTemp)) return false;
    std::string pointer;
    if (!storage.readCopyPointer("", pointer)) return false;
    const bool first = pointer.empty();
    if (first ? (!storage.readCopyPointer(".bak", pointer) || !pointer.empty())
              : pointer != source) return false;
    const char flags = 0x40 | (fresh ? 1 : 0) | (first ? 2 : 0);
    const std::string record = std::string(1, flags) + source + '\0' + target;
    const auto checksum = finalizeCrc(crc32Update(
        kCrcInitial, reinterpret_cast<const uint8_t*>(record.data()), record.size()));
    File file = SD.open(kPendingTemp, FILE_WRITE);
    if (!file || !writeAll(file, &checksum, sizeof(checksum)) ||
        !writeAll(file, record.data(), record.size())) return false;
    file.close();
    if (!SD.rename(kPendingTemp, kPendingCopy)) return false;
    CopyIntent verified;
    if (readCopyIntent(verified) && verified.source == source && verified.target == target &&
        verified.fresh == fresh && verified.first == first) return true;
    SD.remove(kPendingCopy);
    return false;
}

bool rollbackCopy(SceneStorage& storage, const ClearJournal& journal, bool fresh) {
    if (!journal.recover(storage)) return false;
    // Ordinary Clear deliberately preserves the identity high-water mark.
    // An abandoned *new* copy has never issued any identities of its own.
    if (fresh) {
        const auto meta = identityMetaPathFor(journal.project);
        const auto melody = melodyDirectoryFor(journal.project);
        if (!removeIfExists(meta) || !removeIfExists(meta + ".bak") ||
            !removeIfExists(meta + ".tmp") ||
            (SD.exists(melody.c_str()) && !removeEmptyDirectory(melody))) return false;
    }
    return removeIfExists(kPendingCopy);
}
}  // namespace

bool PatternPagingService::finishPendingCopy(SceneStorage& storage) {
    if (storage.recoveryBlocked()) return false;
    if (!SD.exists(kPendingCopy)) return true;
    const auto selected = storage.getCurrentSceneName();
    CopyIntent intent;
    std::string pointer;
    if (!readCopyIntent(intent) || !storage.readCopyPointer("", pointer)) return false;
    const auto& target = intent.target;
    if (selected != target && selected != intent.source) return false;
    if (!pointer.empty()) {
        if (pointer != selected) return false;
    } else {
        // A fallback name alone never authorizes deleting the new copy.
        // The only normal gap is after moving the source pointer to .bak
        // but before promoting the complete target pointer from .tmp.
        std::string backup, temp;
        if (selected != intent.source || !storage.readCopyPointer(".bak", backup) ||
            !storage.readCopyPointer(".tmp", temp)) return false;
        if (intent.first) {
            if (!backup.empty() || (!temp.empty() && temp != target)) return false;
        } else if (backup != intent.source || temp != target) return false;
    }
    const ClearJournal copy(target);
    if (selected == target) {
        // The pointer was promoted last, after a complete JSON and all
        // pages. A cut before clear.done must keep that selected copy.
        if (SD.exists(copy.writing.c_str())) {
            int scope;
            if (!copy.readMarker(copy.writing, scope) || scope != ClearJournal::kAll ||
                !SD.rename(copy.writing.c_str(), copy.done.c_str())) return false;
        }
        if (!copy.recover(storage) || !removeIfExists(kPendingCopy)) return false;
        storage.recordRecovery("SAVE AS");
    } else {
        // The old name can also be a truncated copy name (e.g. Song2 ->
        // Song). With a new JSON already installed, only the verified
        // backup/temp gap proves that promotion has not happened yet.
        if ((!pointer.empty() || intent.first) && SD.exists(copy.writing.c_str()) &&
            storage.copySnapshotPresent(target)) return false;
        storage.restoreSceneSelection(target);
        const bool restored = storage.getCurrentSceneName() == target &&
                              rollbackCopy(storage, copy, intent.fresh);
        storage.restoreSceneSelection(selected);
        if (!restored) return false;
        storage.recordRecovery("ORIGINAL");
    }
    return true;
}

void PatternPagingService::blockProjectAccess() {
    pageRecoveryBlocked = true;
    invalidateResidentPage();
}

bool PatternPagingService::recoverAtBoot(SceneStorage& storage) {
    pageRecoveryBlocked = false;
    if (!finishPendingCopy(storage)) {
        pageRecoveryBlocked = true;
        return false;
    }
    const ClearJournal journal(storage.getCurrentSceneName());
    if (SD.exists(journal.holding.c_str()) || SD.exists(journal.writing.c_str()))
        storage.recordRecovery("PREV SAVE");
    else if (SD.exists(journal.done.c_str())) storage.recordRecovery("SAVED");
    pageRecoveryBlocked = !journal.recover(storage) || !setProjectName(storage.getCurrentSceneName());
    return !pageRecoveryBlocked;
}

bool PatternPagingService::recoverClear(SceneStorage& storage) {
    return finishPendingCopy(storage) &&
           ClearJournal(storage.getCurrentSceneName()).recover(storage);
}

bool PatternPagingService::saveProject(SceneStorage& storage, const SceneManager& manager,
                                      int page, const std::string& source, SaveKind kind) {
    if (storage.recoveryBlocked()) return false;
    const auto project = storage.getCurrentSceneName();
    const bool copy = source != project;
    const bool recovery = kind == SaveKind::Recovery;
    if (recovery && copy) return false;
    if (!validPageIndex(page) || project != currentProjectName() ||
        (copy && SceneStorage::sameSceneName(source, project)) || !ensureDirectory()) return false;
    if (SD.exists(kPendingCopy)) {
        // Save As has already selected the new name in RAM. Resolve any
        // earlier transaction against the actual previous selection.
        if (copy) storage.restoreSceneSelection(source);
        const bool ready = finishPendingCopy(storage);
        if (copy) storage.restoreSceneSelection(project);
        if (!ready) return false;
    }
    const ClearJournal journal(project);
    if (!journal.recover(storage)) return false;
    const bool fresh = copy && !projectSidecarsExist(project);
    if (copy && !beginCopy(storage, source, project, fresh)) return false;
    if (!SD.mkdir(journal.holding.c_str())) {
        if (copy) removeIfExists(kPendingCopy);
        return false;
    }
    const uint32_t generation = copy ? 1 : activeStorageGeneration(page) + 1;
    const int scope = recovery ? ClearJournal::kRecovery + page :
                      copy ? ClearJournal::kAll : page;
    const auto writeSnapshot = [&]() {
        if (recovery) return storage.writeSceneAuto(manager);
        // writeScene publishes the boot pointer. For a copy it must be the
        // final fallible operation, after all other destination work.
        if (copy) return storage.clearSceneAuto() && storage.writeScene(manager);
        return storage.writeScene(manager) && storage.clearSceneAuto();
    };
    if (!storage.clearSceneFiles(Phase::Stage, recovery) ||
        !moveClearPages(project, journal.holding, Phase::Stage, copy ? -1 : page) ||
        !journal.beginWrite(scope) ||
        (copy && !copyProjectPages(source, project)) ||
        !writePage(page, manager.currentScene(), !copy, true, generation) ||
        !writeSnapshot() ||
        (!copy && !SD.rename(journal.writing.c_str(), journal.done.c_str()))) {
        if (!(copy ? rollbackCopy(storage, journal, fresh) : journal.recover(storage)))
            Serial.println("[Save] rollback pending on SD");
        return false;
    }
    if (!recovery) storage.recordRecovery(nullptr);
    GroovePuterPlatform::clearMaterialPublication(project, page);
    activePageIndexStorage() = page;
    residentIndex = page;
    if ((copy && !SD.rename(journal.writing.c_str(), journal.done.c_str())) ||
        !journal.recover(storage) || (copy && !removeIfExists(kPendingCopy)))
        Serial.println("[Save] cleanup pending on SD");
    return true;
}

bool PatternPagingService::replaceWithBlank(SceneStorage& storage, const SceneManager& blank) {
    if (!finishPendingCopy(storage)) return false;
    const auto& project = activeProjectNameStorage();
    if (storage.getCurrentSceneName() != project || !ensureDirectory()) return false;
    const ClearJournal journal(project);
    if (!journal.recover(storage) || !SD.mkdir(journal.holding.c_str())) return false;

    if (!storage.clearSceneFiles(Phase::Stage) ||
        !moveClearPages(project, journal.holding, Phase::Stage) ||
        !journal.beginWrite() ||
        !writePage(0, blank.currentScene(), true, true) ||
        !storage.writeClearedScene(blank) || !storage.clearSceneAuto() ||
        !SD.rename(journal.writing.c_str(), journal.done.c_str())) {
        if (!journal.recover(storage)) Serial.println("[Clear] rollback pending on SD");
        return false;
    }
    // No fallible operation below this point can undo the commit. A failed
    // deletion of retired files is retried the next time the project opens.
    for (int page = 0; page < kMaxPages; ++page)
        GroovePuterPlatform::clearMaterialPublication(project, page);
    storage.recordRecovery(nullptr);
    if (!journal.recover(storage)) Serial.println("[Clear] cleanup pending on SD");
    return true;
}

bool PatternPagingService::clearProjectPages() {
    invalidateResidentPage();
    if (!ensureDirectory()) return false;
    const bool cleared = clearProjectPagesFor(activeProjectNameStorage());
    if (cleared) activePageIndexStorage() = 0;
    return cleared;
}

bool PatternPagingService::clearProjectPages(const std::string& projectName) {
    invalidateResidentPage();
    const std::string project = normalizeProjectName(projectName);
    if (!ensureProjectDirectory(project)) return false;
    const bool cleared = clearProjectPagesFor(project);
    if (cleared && project == activeProjectNameStorage()) activePageIndexStorage() = 0;
    return cleared;
}
