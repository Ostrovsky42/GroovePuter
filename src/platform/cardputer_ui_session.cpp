#include "cardputer_ui_session.h"

#include <cstddef>
#include <cstdint>

#if defined(ARDUINO) && (defined(ESP32) || defined(ESP_PLATFORM))
#include <Preferences.h>
#endif

namespace GroovePuterPlatform {
namespace {

constexpr uint32_t kSessionMagic = 0x47505331u;  // GPS1
constexpr uint16_t kSessionSchema = 1;
constexpr const char* kSessionNamespace = "gp-session";
constexpr const char* kSessionKey = "state";
constexpr const char* kGenerationKey = "generation";
GenerationMode activeGeneration = GenerationMode::Off;
constexpr const char* kSeqtrakBootKey = "seqtrak_boot";

SeqtrakBootView sanitizeSeqtrakBootView(uint8_t raw) {
    return raw <= static_cast<uint8_t>(SeqtrakBootView::Drums)
        ? static_cast<SeqtrakBootView>(raw)
        : SeqtrakBootView::Off;
}

#if !(defined(ARDUINO) && (defined(ESP32) || defined(ESP_PLATFORM)))
SeqtrakBootView g_desktopSeqtrakBootView = SeqtrakBootView::Off;
#endif

struct UiSessionRecord {
    uint32_t magic{kSessionMagic};
    uint16_t schema{kSessionSchema};
    uint16_t payloadSize{sizeof(GroovePuterState::UiSessionState)};
    GroovePuterState::UiSessionState state{};
    uint32_t checksum{0};
};

static_assert(sizeof(UiSessionRecord) <= 32,
              "NVS UI session record must remain compact");

uint32_t checksumRecord(const UiSessionRecord& record) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&record);
    constexpr size_t checksumOffset = offsetof(UiSessionRecord, checksum);
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < checksumOffset; ++i) {
        hash ^= bytes[i];
        hash *= 16777619u;
    }
    return hash;
}

bool validRecord(const UiSessionRecord& record) {
    return record.magic == kSessionMagic &&
           record.schema == kSessionSchema &&
           record.payloadSize == sizeof(GroovePuterState::UiSessionState) &&
           record.checksum == checksumRecord(record);
}

}  // namespace

GenerationMode generationMode() { return activeGeneration; }

void loadDeviceGeneration() {
    uint8_t raw = 0;
#if defined(ARDUINO) && (defined(ESP32) || defined(ESP_PLATFORM))
    Preferences p;
    if (p.begin(kSessionNamespace, true)) {
        raw = p.getUChar(kGenerationKey, 0);
        p.end();
    }
#else
    raw = static_cast<uint8_t>(activeGeneration);
#endif
    activeGeneration = resolveGeneration(raw, atlas4Available());
}

bool saveDeviceGeneration(GenerationMode mode) {
    const auto raw = static_cast<uint8_t>(mode);
    if (resolveGeneration(raw, atlas4Available()) != mode) return false;
    if (mode == activeGeneration) return true;
#if defined(ARDUINO) && (defined(ESP32) || defined(ESP_PLATFORM))
    Preferences p;
    if (!p.begin(kSessionNamespace, false)) return false;
    const bool ok = p.putUChar(kGenerationKey, raw) == 1;
    p.end();
    if (!ok) return false;
#endif
    activeGeneration = mode;
    return true;
}

bool loadCardputerUiSession(GroovePuterState::UiSessionState& state) {
#if defined(ARDUINO) && (defined(ESP32) || defined(ESP_PLATFORM))
    Preferences preferences;
    if (!preferences.begin(kSessionNamespace, true)) return false;

    UiSessionRecord record{};
    const size_t storedSize = preferences.getBytesLength(kSessionKey);
    const size_t read = storedSize == sizeof(record)
        ? preferences.getBytes(kSessionKey, &record, sizeof(record))
        : 0;
    preferences.end();

    if (read != sizeof(record) || !validRecord(record)) return false;
    state = record.state;
    state.activePage = GroovePuterState::resumePage(
        state.activePage, generationMode() == GenerationMode::Atlas4);
    GroovePuterState::sanitizeUiSessionState(state);

    // MIDI Player opens its SD-backed browser immediately when no SMF is
    // loaded. After a cold boot that can race the rest of storage/startup.
    // Start the persisted PERFORM workflow on MIDI KEYBOARD instead; normal
    // runtime navigation can still enter MIDI Player and persist it again.
    if (state.activePage == GroovePuterState::SessionPages::kPlayer) {
        GroovePuterState::rememberWorkflowPage(
            state, GroovePuterState::SessionPages::kPerform);
    }
    return true;
#else
    (void)state;
    return false;
#endif
}

bool saveCardputerUiSession(const GroovePuterState::UiSessionState& state) {
#if defined(ARDUINO) && (defined(ESP32) || defined(ESP_PLATFORM))
    UiSessionRecord record{};
    record.state = state;
    GroovePuterState::sanitizeUiSessionState(record.state);
    record.checksum = checksumRecord(record);

    Preferences preferences;
    if (!preferences.begin(kSessionNamespace, false)) return false;
    const size_t written =
        preferences.putBytes(kSessionKey, &record, sizeof(record));
    preferences.end();
    return written == sizeof(record);
#else
    // Desktop/WASM currently has no device-session backend. Treat the operation
    // as a successful no-op so the UI does not retry forever every five seconds.
    (void)state;
    return true;
#endif
}

SeqtrakBootView loadCardputerSeqtrakBootView() {
#if defined(ARDUINO) && (defined(ESP32) || defined(ESP_PLATFORM))
    Preferences preferences;
    if (!preferences.begin(kSessionNamespace, true)) return SeqtrakBootView::Off;
    const uint8_t raw = preferences.getUChar(kSeqtrakBootKey, 0);
    preferences.end();
    return sanitizeSeqtrakBootView(raw);
#else
    return sanitizeSeqtrakBootView(static_cast<uint8_t>(g_desktopSeqtrakBootView));
#endif
}

bool saveCardputerSeqtrakBootView(SeqtrakBootView view) {
    const SeqtrakBootView sanitized =
        sanitizeSeqtrakBootView(static_cast<uint8_t>(view));
#if defined(ARDUINO) && (defined(ESP32) || defined(ESP_PLATFORM))
    Preferences preferences;
    if (!preferences.begin(kSessionNamespace, false)) return false;
    const size_t written =
        preferences.putUChar(kSeqtrakBootKey, static_cast<uint8_t>(sanitized));
    preferences.end();
    return written == 1;
#else
    g_desktopSeqtrakBootView = sanitized;
    return true;
#endif
}

}  // namespace GroovePuterPlatform
