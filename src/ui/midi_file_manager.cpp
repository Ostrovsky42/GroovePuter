#include "midi_file_manager.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <new>

#include "midi_file_name_policy.h"
#include "arrangement_style.h"
#include "ui_common.h"
#include "ui_utils.h"
#include "ui_widgets.h"
#include "src/midi/smf_player_service.h"

#ifdef ARDUINO
#include <Arduino.h>
#include <SD.h>
#include <cerrno>
#include <dirent.h>
#include <esp_heap_caps.h>
#include <sys/stat.h>
#include "src/platform/cardputer_sd.h"
#endif

namespace GroovePuterUi {
namespace {

int compareIgnoreCase(const char* lhs, const char* rhs) {
    if (!lhs) lhs = "";
    if (!rhs) rhs = "";
    while (*lhs && *rhs) {
        const int a = std::tolower(static_cast<unsigned char>(*lhs));
        const int b = std::tolower(static_cast<unsigned char>(*rhs));
        if (a != b) return a < b ? -1 : 1;
        ++lhs;
        ++rhs;
    }
    if (*lhs == *rhs) return 0;
    return *lhs ? 1 : -1;
}

bool equalIgnoreCase(const char* lhs, const char* rhs) {
    return compareIgnoreCase(lhs, rhs) == 0;
}

void copyText(char* dst, std::size_t size, const char* src) {
    if (!dst || size == 0) return;
    std::snprintf(dst, size, "%s", src ? src : "");
}

void drawEntryIcon(IGfx& gfx, int x, int y,
                   MidiFileManager::EntryKind kind, IGfxColor color) {
    using Kind = MidiFileManager::EntryKind;
    if (kind == Kind::Parent) {
        gfx.drawLine(x, y + 3, x + 3, y, color);
        gfx.drawLine(x, y + 3, x + 3, y + 6, color);
        gfx.fillRect(x + 1, y + 3, 8, 1, color);
        gfx.fillRect(x + 8, y, 1, 3, color);
    } else if (kind == Kind::Directory) {
        gfx.fillRect(x, y, 4, 2, color);
        gfx.drawRect(x, y + 1, 10, 6, color);
        gfx.fillRect(x + 1, y + 3, 8, 1, color);
    } else {
        gfx.fillRect(x + 4, y, 1, 6, color);
        gfx.fillRect(x + 5, y, 2, 1, color);
        gfx.fillRect(x + 7, y + 1, 1, 2, color);
        gfx.fillRect(x + 1, y + 5, 3, 2, color);
        gfx.fillRect(x + 2, y + 4, 2, 1, color);
    }
}

// Keep the current folder and the rename cursor visible at the right edge.
void drawTextTail(IGfx& gfx, int x, int y, int width, const char* text) {
    if (gfx.textWidth(text) > width) {
        gfx.drawText(x, y, "...");
        const int dots = gfx.textWidth("...");
        x += dots;
        width -= dots;
        while (*text && gfx.textWidth(text) > width) {
            const char* slash = std::strchr(text + 1, '/');
            text = slash ? slash : text + 1;
        }
    }
    gfx.drawText(x, y, text);
}

#ifdef ARDUINO
struct DirectoryEntryInfo {
    const char* name{nullptr};
    bool directory{false};
    uint32_t sizeBytes{0};
};

bool buildVfsPath(const char* logicalPath,
                  const char* childName,
                  char* output,
                  std::size_t outputSize) {
    const char* mountpoint = SD.mountpoint();
    if (!mountpoint || !logicalPath || !output || outputSize == 0) return false;
    const int written = childName
        ? std::snprintf(output, outputSize, "%s%s/%s",
                        mountpoint, logicalPath, childName)
        : std::snprintf(output, outputSize, "%s%s", mountpoint, logicalPath);
    return written > 0 && static_cast<std::size_t>(written) < outputSize;
}

bool inspectDirectoryEntry(const char* logicalPath,
                           const dirent& raw,
                           bool includeSize,
                           DirectoryEntryInfo& info) {
    info = DirectoryEntryInfo{};
    if (raw.d_name[0] == '\0' || raw.d_name[0] == '.') return false;

    bool directory = false;
    if (raw.d_type == DT_DIR) {
        directory = true;
    } else if (raw.d_type != DT_REG) {
        char path[MidiFileManager::kPathBytes + MidiFileManager::kNameBytes + 8]{};
        struct stat metadata {};
        if (!buildVfsPath(logicalPath, raw.d_name, path, sizeof(path)) ||
            stat(path, &metadata) != 0) {
            return false;
        }
        directory = S_ISDIR(metadata.st_mode);
        if (!directory && !S_ISREG(metadata.st_mode)) return false;
        if (includeSize && !directory) {
            info.sizeBytes = static_cast<uint32_t>(metadata.st_size);
        }
    }

    if (!directory && !midiFilenameIsVisibleAndSupported(raw.d_name)) return false;
    if (std::strlen(raw.d_name) >= MidiFileManager::kNameBytes) return false;

    info.name = raw.d_name;
    info.directory = directory;
    if (includeSize && !directory && info.sizeBytes == 0) {
        char path[MidiFileManager::kPathBytes + MidiFileManager::kNameBytes + 8]{};
        struct stat metadata {};
        if (buildVfsPath(logicalPath, raw.d_name, path, sizeof(path)) &&
            stat(path, &metadata) == 0) {
            info.sizeBytes = static_cast<uint32_t>(metadata.st_size);
        }
    }
    return true;
}

void logDirectoryState(const char* state,
                       const char* stage,
                       const char* path,
                       int directories,
                       int files,
                       int shown,
                       int errorNumber) {
    const size_t freeInternal =
        heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const size_t largestInternal =
        heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    Serial.printf("[MIDI-FILES] %s stage=%s path=%s dirs=%d files=%d shown=%d "
                  "errno=%d freeInt=%u largest=%u\n",
                  state ? state : "unknown",
                  stage ? stage : "unknown",
                  path ? path : "",
                  directories,
                  files,
                  shown,
                  errorNumber,
                  static_cast<unsigned>(freeInternal),
                  static_cast<unsigned>(largestInternal));
}
#endif

}  // namespace

MidiFileManager::MidiFileManager() = default;

void MidiFileManager::activateBrowserWorkspace() {
    if (browserWorkspaceActive_) return;
    new (&workspace_.entries) EntryWindow{};
    browserWorkspaceActive_ = true;
    windowStart_ = 0;
    windowCount_ = 0;
}

MidiImporter::ScanResult& MidiFileManager::beginImportScan() {
    new (&workspace_.importScan) MidiImporter::ScanResult{};
    browserWorkspaceActive_ = false;
    windowStart_ = 0;
    windowCount_ = 0;
    return workspace_.importScan;
}

const MidiImporter::ScanResult& MidiFileManager::importScanResult() const {
    return workspace_.importScan;
}

const char* MidiFileManager::storageFailureMessage() const {
    if (storageFailure_ == StorageFailure::DirectoryOpenFailed) {
        return "MIDI folder open failed";
    }
    if (storageFailure_ == StorageFailure::DirectoryReadFailed) {
        return "MIDI folder read failed";
    }
    return "SD unavailable";
}

MidiFileManager& midiFileManager() {
    static MidiFileManager manager;
    return manager;
}

namespace {
bool isMidiRootPath(const char* path) {
    return std::strcmp(path, GroovePuterStorage::kMidiDirectory) == 0;
}
const char* midiBrowseRoot() { return GroovePuterStorage::kMidiDirectory; }
bool underMidiRoot(const char* path) {
    const size_t len = sizeof(GroovePuterStorage::kMidiDirectory) - 1;
    return std::strncmp(path, GroovePuterStorage::kMidiDirectory, len) == 0 &&
           (path[len] == '\0' || path[len] == '/');
}
}  // namespace

void MidiFileManager::open() {
    if (!underMidiRoot(currentPath_) || std::strstr(currentPath_, "..") != nullptr) {
        copyText(currentPath_, sizeof(currentPath_), midiBrowseRoot());
    }
    mode_ = Mode::Browse;
    deleteConfirmed_ = false;
    refresh();
}

bool MidiFileManager::refresh() {
    char previousName[kNameBytes]{};
    EntryKind previousKind = EntryKind::MidiFile;
    if (const Entry* previous = selectedEntry()) {
        copyText(previousName, sizeof(previousName), previous->name);
        previousKind = previous->kind;
    }
    activateBrowserWorkspace();

    int previousIndex = -1;
    if (!scanDirectorySummary(previousName, previousKind, &previousIndex)) {
        selection_ = 0;
        scroll_ = 0;
        windowStart_ = 0;
        windowCount_ = 0;
        for (Entry& entry : workspace_.entries) entry = Entry{};
        return false;
    }
    if (previousIndex >= 0) selection_ = previousIndex;
    if (selection_ >= entryCount_) selection_ = entryCount_ > 0 ? entryCount_ - 1 : 0;
    if (selection_ < 0) selection_ = 0;
    ensureSelectionVisible();
    mode_ = Mode::Browse;
    deleteConfirmed_ = false;
    return storageReady_;
}

bool MidiFileManager::scanDirectorySummary(const char* selectedName,
                                           EntryKind selectedKind,
                                           int* selectedIndex) {
    entryCount_ = 0;
    directoryCount_ = 0;
    fileCount_ = 0;
    storageReady_ = false;
    truncated_ = false;
    storageFailure_ = StorageFailure::None;
    if (selectedIndex) *selectedIndex = -1;

#ifdef ARDUINO
    if (!GroovePuterPlatform::ensureCardputerSdMounted()) {
        storageFailure_ = StorageFailure::SdUnavailable;
        logDirectoryState("unavailable", "mount", currentPath_, 0, 0, 0, 0);
        return false;
    }

    bool exists = SD.exists(currentPath_);
    if (!exists && !isMidiRootPath(currentPath_)) {
        copyText(currentPath_, sizeof(currentPath_), midiBrowseRoot());
        exists = SD.exists(currentPath_);
    }
    if (!exists && isMidiRootPath(currentPath_)) {
        exists = SD.mkdir(currentPath_);
    }
    if (!exists) {
        storageFailure_ = StorageFailure::DirectoryOpenFailed;
        logDirectoryState("open failed", "exists", currentPath_, 0, 0, 0, errno);
        return false;
    }

    char vfsPath[kPathBytes + 8]{};
    if (!buildVfsPath(currentPath_, nullptr, vfsPath, sizeof(vfsPath))) {
        storageFailure_ = StorageFailure::DirectoryOpenFailed;
        logDirectoryState("open failed", "path", currentPath_, 0, 0, 0, ENAMETOOLONG);
        return false;
    }

    errno = 0;
    DIR* root = opendir(vfsPath);
    if (!root) {
        storageFailure_ = StorageFailure::DirectoryOpenFailed;
        logDirectoryState("open failed", "summary", currentPath_, 0, 0, 0, errno);
        return false;
    }
    storageReady_ = true;

    const int parentCount = !isMidiRootPath(currentPath_) ? 1 : 0;
    int selectedFileOffset = -1;

    int summaryError = 0;
    while (true) {
        errno = 0;
        dirent* raw = readdir(root);
        if (!raw) {
            summaryError = errno;
            break;
        }
        DirectoryEntryInfo info;
        if (!inspectDirectoryEntry(currentPath_, *raw, false, info)) {
            if (raw->d_name[0] != '\0' && raw->d_name[0] != '.' &&
                std::strlen(raw->d_name) >= kNameBytes) {
                truncated_ = true;
            }
            continue;
        }
        if (std::strlen(info.name) >= kNameBytes) {
            truncated_ = true;
            continue;
        }
        if (info.directory) {
            if (selectedIndex && selectedKind == EntryKind::Directory &&
                equalIgnoreCase(info.name, selectedName)) {
                *selectedIndex = parentCount + directoryCount_;
            }
            ++directoryCount_;
        } else {
            if (selectedKind == EntryKind::MidiFile &&
                equalIgnoreCase(info.name, selectedName)) {
                selectedFileOffset = fileCount_;
            }
            ++fileCount_;
        }
    }
    entryCount_ = parentCount + directoryCount_ + fileCount_;
    if (selectedIndex && selectedKind == EntryKind::Parent && parentCount > 0 &&
        equalIgnoreCase(selectedName, "..")) {
        *selectedIndex = 0;
    } else if (selectedIndex && selectedFileOffset >= 0) {
        *selectedIndex = parentCount + directoryCount_ + selectedFileOffset;
    }

    if (summaryError != 0) {
        closedir(root);
        storageReady_ = false;
        storageFailure_ = StorageFailure::DirectoryReadFailed;
        logDirectoryState("read incomplete", "summary", currentPath_,
                          directoryCount_, fileCount_, 0, summaryError);
        return false;
    }

    const int targetSelection = selectedIndex && *selectedIndex >= 0
        ? *selectedIndex
        : std::max(0, std::min(selection_, entryCount_ > 0 ? entryCount_ - 1 : 0));
    const int maxScroll = std::max(0, entryCount_ - visibleRows_);
    scroll_ = std::max(0, std::min(targetSelection, maxScroll));
    const int maxWindowStart = std::max(0, entryCount_ - kWindowEntries);
    windowStart_ = std::max(0, std::min(scroll_, maxWindowStart));
    windowCount_ = std::min(kWindowEntries, entryCount_ - windowStart_);
    for (Entry& entry : workspace_.entries) entry = Entry{};
    if (parentCount > 0 && windowStart_ == 0 && windowCount_ > 0) {
        workspace_.entries[0].kind = EntryKind::Parent;
        copyText(workspace_.entries[0].name,
                 sizeof(workspace_.entries[0].name), "..");
    }

    rewinddir(root);
    int secondDirectoryCount = 0;
    int secondFileCount = 0;
    int windowError = 0;
    while (true) {
        errno = 0;
        dirent* raw = readdir(root);
        if (!raw) {
            windowError = errno;
            break;
        }
        DirectoryEntryInfo info;
        if (!inspectDirectoryEntry(currentPath_, *raw, true, info)) continue;
        const int index = info.directory
            ? parentCount + secondDirectoryCount++
            : parentCount + directoryCount_ + secondFileCount++;
        if (index >= windowStart_ && index < windowStart_ + windowCount_) {
            Entry& entry = workspace_.entries[index - windowStart_];
            copyText(entry.name, sizeof(entry.name), info.name);
            entry.kind = info.directory ? EntryKind::Directory : EntryKind::MidiFile;
            entry.sizeBytes = info.directory ? 0u : info.sizeBytes;
        }
    }
    closedir(root);
    if (windowError != 0 || secondDirectoryCount != directoryCount_ ||
        secondFileCount != fileCount_) {
        storageReady_ = false;
        storageFailure_ = StorageFailure::DirectoryReadFailed;
        windowCount_ = 0;
        logDirectoryState("read incomplete", "initial-window", currentPath_,
                          secondDirectoryCount, secondFileCount, 0, windowError);
        return false;
    }
    logDirectoryState(entryCount_ == 0 ? "empty" : "ready", "initial-window",
                      currentPath_, directoryCount_, fileCount_, windowCount_, 0);
#else
    (void)selectedName;
    (void)selectedKind;
#endif
    return storageReady_;
}

bool MidiFileManager::loadWindow(int firstIndex) {
    activateBrowserWorkspace();
    for (Entry& entry : workspace_.entries) entry = Entry{};
    windowCount_ = 0;
    if (!storageReady_ || entryCount_ <= 0) {
        windowStart_ = 0;
        return storageReady_;
    }
    const int maxStart = std::max(0, entryCount_ - kWindowEntries);
    windowStart_ = std::max(0, std::min(firstIndex, maxStart));
    windowCount_ = std::min(kWindowEntries, entryCount_ - windowStart_);

#ifdef ARDUINO
    char vfsPath[kPathBytes + 8]{};
    if (!buildVfsPath(currentPath_, nullptr, vfsPath, sizeof(vfsPath))) {
        storageReady_ = false;
        storageFailure_ = StorageFailure::DirectoryOpenFailed;
        logDirectoryState("open failed", "window-path", currentPath_,
                          directoryCount_, fileCount_, 0, ENAMETOOLONG);
        windowCount_ = 0;
        return false;
    }

    errno = 0;
    DIR* root = opendir(vfsPath);
    if (!root) {
        storageReady_ = false;
        storageFailure_ = GroovePuterPlatform::cardputerSdMounted()
            ? StorageFailure::DirectoryOpenFailed
            : StorageFailure::SdUnavailable;
        logDirectoryState("open failed", "window", currentPath_,
                          directoryCount_, fileCount_, 0, errno);
        windowCount_ = 0;
        return false;
    }

    const int parentCount = !isMidiRootPath(currentPath_) ? 1 : 0;
    if (parentCount > 0 && windowStart_ == 0) {
        workspace_.entries[0].kind = EntryKind::Parent;
        copyText(workspace_.entries[0].name,
                 sizeof(workspace_.entries[0].name), "..");
    }
    int directoryIndex = 0;
    int fileIndex = 0;
    int readError = 0;
    while (true) {
        errno = 0;
        dirent* raw = readdir(root);
        if (!raw) {
            readError = errno;
            break;
        }
        DirectoryEntryInfo info;
        if (!inspectDirectoryEntry(currentPath_, *raw, true, info)) continue;
        const int index = info.directory
            ? parentCount + directoryIndex++
            : parentCount + directoryCount_ + fileIndex++;
        if (index >= windowStart_ && index < windowStart_ + windowCount_) {
            Entry& entry = workspace_.entries[index - windowStart_];
            copyText(entry.name, sizeof(entry.name), info.name);
            entry.kind = info.directory ? EntryKind::Directory : EntryKind::MidiFile;
            entry.sizeBytes = info.directory ? 0u : info.sizeBytes;
        }
    }
    closedir(root);
    if (readError != 0 || directoryIndex != directoryCount_ ||
        fileIndex != fileCount_) {
        storageReady_ = false;
        storageFailure_ = StorageFailure::DirectoryReadFailed;
        windowCount_ = 0;
        logDirectoryState("read incomplete", "window", currentPath_,
                          directoryIndex, fileIndex, 0, readError);
        return false;
    }
    logDirectoryState("ready", "window", currentPath_, directoryCount_,
                      fileCount_, windowCount_, 0);
#endif
    return true;
}

const MidiFileManager::Entry* MidiFileManager::entryAt(int index) const {
    if (!browserWorkspaceActive_) return nullptr;
    if (index < windowStart_ || index >= windowStart_ + windowCount_) return nullptr;
    return &workspace_.entries[index - windowStart_];
}

MidiFileManager::Entry* MidiFileManager::entryAt(int index) {
    if (!browserWorkspaceActive_) return nullptr;
    if (index < windowStart_ || index >= windowStart_ + windowCount_) return nullptr;
    return &workspace_.entries[index - windowStart_];
}

const MidiFileManager::Entry* MidiFileManager::selectedEntry() const {
    if (selection_ < 0 || selection_ >= entryCount_) return nullptr;
    return entryAt(selection_);
}

MidiFileManager::Entry* MidiFileManager::selectedEntry() {
    if (selection_ < 0 || selection_ >= entryCount_) return nullptr;
    return entryAt(selection_);
}

bool MidiFileManager::buildPathForEntry(const Entry& entry,
                                        char* output,
                                        std::size_t outputSize) const {
    if (!output || outputSize == 0 || entry.kind == EntryKind::Parent) return false;
    const int written = std::snprintf(output, outputSize, "%s/%s", currentPath_, entry.name);
    return written > 0 && static_cast<std::size_t>(written) < outputSize;
}

bool MidiFileManager::selectedFilePath(char* output, std::size_t outputSize) const {
    const Entry* entry = selectedEntry();
    return entry && entry->kind == EntryKind::MidiFile &&
           buildPathForEntry(*entry, output, outputSize);
}

bool MidiFileManager::navigateInto(const Entry& entry) {
    if (entry.kind != EntryKind::Directory) return false;
#ifdef ARDUINO
    char path[kPathBytes]{};
    if (!buildPathForEntry(entry, path, sizeof(path)) || !SD.exists(path)) return false;
    char previousPath[kPathBytes]{};
    copyText(previousPath, sizeof(previousPath), currentPath_);
    copyText(currentPath_, sizeof(currentPath_), path);
    selection_ = 0;
    scroll_ = 0;
    if (refresh()) return true;
    copyText(currentPath_, sizeof(currentPath_), previousPath);
    refresh();
    return false;
#else
    (void)entry;
    return false;
#endif
}

bool MidiFileManager::navigateUp() {
    if (isMidiRootPath(currentPath_)) return false;
    char* slash = std::strrchr(currentPath_, '/');
    if (!slash || slash <= currentPath_ + 4) {
        copyText(currentPath_, sizeof(currentPath_), midiBrowseRoot());
    } else {
        *slash = '\0';
    }
    selection_ = 0;
    scroll_ = 0;
    refresh();
    return true;
}

void MidiFileManager::moveSelection(int delta) {
    if (entryCount_ <= 0 || delta == 0) return;
    selection_ += delta;
    if (selection_ < 0) selection_ = 0;
    if (selection_ >= entryCount_) selection_ = entryCount_ - 1;
    ensureSelectionVisible();
}

void MidiFileManager::ensureSelectionVisible() {
    if (visibleRows_ < 1) visibleRows_ = 1;
    if (selection_ < scroll_) scroll_ = selection_;
    if (selection_ >= scroll_ + visibleRows_) {
        scroll_ = selection_ - visibleRows_ + 1;
    }
    const int maxScroll = std::max(0, entryCount_ - visibleRows_);
    if (scroll_ > maxScroll) scroll_ = maxScroll;
    if (scroll_ < 0) scroll_ = 0;
    const int requiredEnd = std::min(entryCount_, scroll_ + visibleRows_);
    if (scroll_ < windowStart_ || requiredEnd > windowStart_ + windowCount_) {
        loadWindow(scroll_);
    }
}

void MidiFileManager::selectEntryByName(const char* name, EntryKind kind) {
    if (!name || name[0] == '\0') return;
    int index = -1;
    if (scanDirectorySummary(name, kind, &index) && index >= 0) {
        windowCount_ = 0;
        selection_ = index;
        ensureSelectionVisible();
    }
}

bool MidiFileManager::selectedFileIsInUse() const {
    const Entry* entry = selectedEntry();
    if (!entry || entry->kind != EntryKind::MidiFile) return false;
    GroovePuterMidi::ISmfPlayerService* player = GroovePuterMidi::smfPlayerService();
    if (!player) return false;
    char selectedPath[kPathBytes]{};
    char loadedPath[kPathBytes]{};
    if (!buildPathForEntry(*entry, selectedPath, sizeof(selectedPath)) ||
        !player->currentFilePath(loadedPath, sizeof(loadedPath))) {
        return false;
    }
    return equalIgnoreCase(selectedPath, loadedPath);
}

void MidiFileManager::beginRename() {
    const Entry* entry = selectedEntry();
    if (!entry || entry->kind != EntryKind::MidiFile) {
        UI::showToast("Select a MIDI file", 800);
        return;
    }
    if (selectedFileIsInUse()) {
        UI::showToast("MIDI file is in use", 1000);
        return;
    }
    copyText(renameBuffer_, sizeof(renameBuffer_), entry->name);
    const std::size_t length = std::strlen(renameBuffer_);
    if (length >= 4 && midiEndsWithExtension(renameBuffer_)) {
        renameBuffer_[length - 4] = '\0';
    }
    mode_ = Mode::Rename;
}

void MidiFileManager::commitRename() {
    const Entry* entry = selectedEntry();
    if (!entry || entry->kind != EntryKind::MidiFile) {
        cancelOperation();
        return;
    }
#ifdef ARDUINO
    char newName[kNameBytes]{};
    if (!buildMidiFilenameFromStem(renameBuffer_, newName, sizeof(newName))) {
        UI::showToast("Invalid MIDI name", 900);
        return;
    }
    if (equalIgnoreCase(newName, entry->name)) {
        cancelOperation();
        return;
    }

    char oldPath[kPathBytes]{};
    char newPath[kPathBytes]{};
    const int newPathLength =
        std::snprintf(newPath, sizeof(newPath), "%s/%s", currentPath_, newName);
    if (!buildPathForEntry(*entry, oldPath, sizeof(oldPath)) ||
        newPathLength <= 0 ||
        static_cast<std::size_t>(newPathLength) >= sizeof(newPath)) {
        UI::showToast("MIDI path too long", 900);
        return;
    }
    if (SD.exists(newPath)) {
        UI::showToast("Name already exists", 1000);
        return;
    }
    if (!SD.rename(oldPath, newPath)) {
        UI::showToast("Rename failed", 900);
        return;
    }
    mode_ = Mode::Browse;
    refresh();
    selectEntryByName(newName, EntryKind::MidiFile);
    UI::showToast("MIDI renamed", 800);
#else
    UI::showToast("SD unavailable", 900);
#endif
}

void MidiFileManager::beginDelete() {
    const Entry* entry = selectedEntry();
    if (!entry || entry->kind != EntryKind::MidiFile) {
        UI::showToast("Select a MIDI file", 800);
        return;
    }
    if (selectedFileIsInUse()) {
        UI::showToast("MIDI file is in use", 1000);
        return;
    }
    deleteConfirmed_ = false;
    mode_ = Mode::ConfirmDelete;
}

void MidiFileManager::commitDelete() {
    const Entry* entry = selectedEntry();
    if (!entry || entry->kind != EntryKind::MidiFile) {
        cancelOperation();
        return;
    }
#ifdef ARDUINO
    char path[kPathBytes]{};
    if (!buildPathForEntry(*entry, path, sizeof(path))) {
        UI::showToast("MIDI path too long", 900);
        return;
    }
    if (!SD.remove(path)) {
        UI::showToast("Delete failed", 900);
        return;
    }
    mode_ = Mode::Browse;
    refresh();
    UI::showToast("MIDI deleted", 800);
#else
    UI::showToast("SD unavailable", 900);
#endif
}

void MidiFileManager::cancelOperation() {
    mode_ = Mode::Browse;
    deleteConfirmed_ = false;
}

MidiFileManager::EventResult MidiFileManager::handleEvent(
        UIEvent& event,
        char* activatedPath,
        std::size_t activatedPathSize) {
    if (event.event_type != GROOVEPUTER_KEY_DOWN) return EventResult::NotHandled;
    if (activatedPath && activatedPathSize > 0) activatedPath[0] = '\0';

    if (mode_ == Mode::Rename) {
        if (event.scancode == GROOVEPUTER_ESCAPE) {
            cancelOperation();
            return EventResult::Consumed;
        }
        if (event.key == '\b') {
            const std::size_t length = std::strlen(renameBuffer_);
            if (length > 0) renameBuffer_[length - 1] = '\0';
            return EventResult::Consumed;
        }
        if (event.key == '\n' || event.key == '\r') {
            commitRename();
            return EventResult::Consumed;
        }
        if (midiRenameCharacterAllowed(event.key)) {
            const std::size_t length = std::strlen(renameBuffer_);
            if (length + 5 < sizeof(renameBuffer_)) {
                renameBuffer_[length] = event.key;
                renameBuffer_[length + 1] = '\0';
            }
            return EventResult::Consumed;
        }
        return EventResult::Consumed;
    }

    if (mode_ == Mode::ConfirmDelete) {
        if (event.scancode == GROOVEPUTER_ESCAPE || event.key == '\b') {
            cancelOperation();
            return EventResult::Consumed;
        }
        if (event.scancode == GROOVEPUTER_LEFT || event.key == 'n' || event.key == 'N') {
            deleteConfirmed_ = false;
            return EventResult::Consumed;
        }
        if (event.scancode == GROOVEPUTER_RIGHT || event.key == 'y' || event.key == 'Y') {
            deleteConfirmed_ = true;
            return EventResult::Consumed;
        }
        if (event.key == '\n' || event.key == '\r') {
            if (deleteConfirmed_) commitDelete();
            else cancelOperation();
            return EventResult::Consumed;
        }
        return EventResult::Consumed;
    }

    if (event.scancode == GROOVEPUTER_UP) {
        moveSelection(-1);
        return EventResult::Consumed;
    }
    if (event.scancode == GROOVEPUTER_DOWN) {
        moveSelection(1);
        return EventResult::Consumed;
    }
    if (event.scancode == GROOVEPUTER_ESCAPE || event.key == '\b') {
        return navigateUp() ? EventResult::Consumed : EventResult::CloseRequested;
    }
    if (event.key == 'f' || event.key == 'F') {
        refresh();
        UI::showToast(storageReady_ ? "MIDI list refreshed"
                                    : storageFailureMessage(),
                      800);
        return EventResult::Consumed;
    }
    if (event.key == 'r' || event.key == 'R') {
        beginRename();
        return EventResult::Consumed;
    }
    if (event.key == 'x' || event.key == 'X') {
        beginDelete();
        return EventResult::Consumed;
    }
    if (event.key == '\n' || event.key == '\r') {
        const Entry* entry = selectedEntry();
        if (!entry) return EventResult::Consumed;
        if (entry->kind == EntryKind::Parent) {
            navigateUp();
            return EventResult::Consumed;
        }
        if (entry->kind == EntryKind::Directory) {
            if (!navigateInto(*entry)) UI::showToast("Folder unavailable", 900);
            return EventResult::Consumed;
        }
        if (activatedPath &&
            buildPathForEntry(*entry, activatedPath, activatedPathSize)) {
            return EventResult::FileActivated;
        }
        UI::showToast("MIDI path too long", 900);
        return EventResult::Consumed;
    }
    return EventResult::NotHandled;
}

void MidiFileManager::draw(IGfx& gfx,
                           const Rect& bounds,
                           const char* purposeLabel) {
    const auto style = UI::arrangementStyle();
    const bool player = purposeLabel && std::strcmp(purposeLabel, "PLAYER") == 0;
    const int lineHeight = std::max(8, gfx.fontHeight());
    const int pathY = bounds.y + 2 + (player ? 0 : lineHeight + 2);
    const int listTop = pathY + lineHeight + 5;
    const int listBottom = bounds.y + bounds.h - (player ? 1 : lineHeight + 4);
    // Both hosts scroll by the same page. PLAYER uses the spare room for spacing.
    const int pageHeight = bounds.h - 3 * lineHeight - 10;
    visibleRows_ = std::clamp(pageHeight / (lineHeight + 2), 1, 7);
    ensureSelectionVisible();

    gfx.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, style.background);
    const int left = bounds.x + 4;
    const int right = bounds.x + bounds.w - 4;
    if (!player) {
        char title[48];
        std::snprintf(title, sizeof(title), "MIDI FILES / %s",
                      purposeLabel ? purposeLabel : "BROWSE");
        gfx.setTextColor(style.ink);
        Widgets::drawClippedText(gfx, left, bounds.y + 1, right - left, title);
        if (mode_ == Mode::Browse) {
            gfx.setTextColor(style.secondary);
            Widgets::drawClippedText(gfx, left, listBottom + 2, right - left,
                                     "ENT OPEN  R RENAME  X DEL  F REFRESH");
        }
    }
    if (mode_ == Mode::Rename) return drawRenameOverlay(gfx, bounds);
    if (mode_ == Mode::ConfirmDelete) return drawDeleteOverlay(gfx, bounds);

    int pathRight = right;
    if (storageReady_ && entryCount_ > 0) {
        char position[24];
        std::snprintf(position, sizeof(position), "%02d/%02d%s",
                      selection_ + 1, entryCount_, truncated_ ? "+" : "");
        pathRight -= gfx.textWidth(position);
        gfx.setTextColor(style.ink);
        gfx.drawText(pathRight, pathY, position);
        pathRight -= 8;
    }
    gfx.setTextColor(style.secondary);
    drawTextTail(gfx, left, pathY, pathRight - left, currentPath_);
    gfx.fillRect(left, listTop - 3, right - left, 1, style.rule);
    drawRows(gfx, bounds, listTop, listBottom);
}

void MidiFileManager::drawRows(IGfx& gfx,
                               const Rect& bounds,
                               int listTop,
                               int listBottom) {
    const auto style = UI::arrangementStyle();
    const int rowHeight = (listBottom - listTop) / visibleRows_;
    if (!storageReady_ || entryCount_ == 0) {
        const char* message = storageReady_ ? "NO MIDI FILES" : "SD UNAVAILABLE";
        if (storageFailure_ == StorageFailure::DirectoryOpenFailed) {
            message = "MIDI FOLDER OPEN FAILED";
        } else if (storageFailure_ == StorageFailure::DirectoryReadFailed) {
            message = "MIDI FOLDER READ FAILED";
        }
        const char* hint = storageReady_ ? "COPY .MID TO " GROOVEPUTER_DATA_ROOT "/midi"
                                         : "F RETRY";
        const int centerY = (listTop + listBottom) / 2;
        gfx.setTextColor(storageReady_ ? style.text : style.warning);
        gfx.drawText(bounds.x + (bounds.w - gfx.textWidth(message)) / 2,
                     centerY - 11, message);
        gfx.setTextColor(style.secondary);
        gfx.drawText(bounds.x + (bounds.w - gfx.textWidth(hint)) / 2,
                     centerY + 3, hint);
        return;
    }

    const int left = bounds.x + 4;
    const int right = bounds.x + bounds.w - 8;
    if (entryCount_ > visibleRows_) {
        const int railX = bounds.x + bounds.w - 3;
        const int railHeight = rowHeight * visibleRows_ - 2;
        const int thumb = std::max(4, railHeight * visibleRows_ / entryCount_);
        const int top = listTop + 1;
        const int offset = (railHeight - thumb) * scroll_ / (entryCount_ - visibleRows_);
        gfx.fillRect(railX, top, 1, railHeight, style.rule);
        gfx.fillRect(railX, top + offset, 1, thumb, style.ink);
    }

    for (int row = 0; row < visibleRows_; ++row) {
        const int index = scroll_ + row;
        if (index >= entryCount_) break;
        const Entry* entryPtr = entryAt(index);
        if (!entryPtr) break;
        const Entry& entry = *entryPtr;
        const bool selected = index == selection_;
        const int y = listTop + row * rowHeight;
        const int textY = y + (rowHeight - gfx.fontHeight()) / 2;
        int nameRight = right;
        if (entry.kind == EntryKind::MidiFile) {
            char sizeText[16];
            if (entry.sizeBytes < 1024u) {
                std::snprintf(sizeText, sizeof(sizeText), "%lu B",
                              static_cast<unsigned long>(entry.sizeBytes));
            } else {
                const uint32_t kb = 1u + (entry.sizeBytes - 1u) / 1024u;
                std::snprintf(sizeText, sizeof(sizeText), "%lu KB",
                              static_cast<unsigned long>(kb));
            }
            const int sizeX = right - gfx.textWidth(sizeText);
            gfx.setTextColor(selected ? style.text : style.secondary);
            gfx.drawText(sizeX, textY, sizeText);
            nameRight = sizeX - 8;
        }

        const char* name = entry.kind == EntryKind::Parent ? "Back" : entry.name;
        const int nameX = left + 17;
        const int nameWidth = nameRight - nameX;
        if (selected) {
            const int width = std::min(nameWidth, gfx.textWidth(name));
            gfx.fillRect(left, y + 1, nameX - left + width + 3, rowHeight - 2, style.cursor);
        }
        drawEntryIcon(gfx, left + 3, textY, entry.kind,
                      selected ? style.background : style.ink);
        gfx.setTextColor(selected ? style.background : style.text);
        Widgets::drawClippedFilename(gfx, nameX, textY, nameWidth, name);
    }
}

void MidiFileManager::drawRenameOverlay(IGfx& gfx, const Rect& bounds) {
    const auto style = UI::arrangementStyle();
    const int width = std::min(220, bounds.w - 12);
    const int height = 60;
    const int x = bounds.x + (bounds.w - width) / 2;
    const int y = bounds.y + (bounds.h - height) / 2;
    gfx.fillRect(x, y, width, height, style.background);
    gfx.drawRect(x, y, width, height, style.rule);
    gfx.setTextColor(style.ink);
    gfx.drawText(x + 7, y + 6, "RENAME MIDI");
    gfx.fillRect(x + 6, y + 20, width - 12, 17, style.cursor);
    gfx.setTextColor(style.background);
    char input[kNameBytes + 8];
    std::snprintf(input, sizeof(input), "%s_.mid", renameBuffer_);
    drawTextTail(gfx, x + 9, y + 25, width - 18, input);
    gfx.setTextColor(style.secondary);
    gfx.drawText(x + 7, y + 44, "ENTER SAVE   ESC CANCEL");
}

void MidiFileManager::drawDeleteOverlay(IGfx& gfx, const Rect& bounds) {
    const auto style = UI::arrangementStyle();
    const Entry* entry = selectedEntry();
    const int width = std::min(220, bounds.w - 12);
    const int height = 62;
    const int x = bounds.x + (bounds.w - width) / 2;
    const int y = bounds.y + (bounds.h - height) / 2;
    gfx.fillRect(x, y, width, height, style.background);
    gfx.drawRect(x, y, width, height, style.rule);
    gfx.setTextColor(style.warning);
    gfx.drawText(x + 7, y + 6, "DELETE MIDI FILE?");
    gfx.setTextColor(style.text);
    Widgets::drawClippedFilename(gfx, x + 7, y + 21, width - 14, entry ? entry->name : "?");

    const int noX = x + width / 2 - 52;
    const int yesX = x + width / 2 + 4;
    gfx.fillRect(deleteConfirmed_ ? yesX : noX, y + 38, 48, 16,
                 deleteConfirmed_ ? style.warning : style.cursor);
    gfx.setTextColor(deleteConfirmed_ ? style.secondary : style.background);
    gfx.drawText(noX + (48 - gfx.textWidth("NO")) / 2, y + 42, "NO");
    gfx.setTextColor(deleteConfirmed_ ? style.background : style.secondary);
    gfx.drawText(yesX + (48 - gfx.textWidth("YES")) / 2, y + 42, "YES");
}

}  // namespace GroovePuterUi
