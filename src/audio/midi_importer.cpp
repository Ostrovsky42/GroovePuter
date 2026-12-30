#include "midi_importer.h"
#include "pattern_placement.h"
#include <Arduino.h>
#include "../../scenes.h"
#include <SD.h>

namespace {
static inline int clampInt(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

// Keep imported dynamics musical but avoid clipping-heavy accents on tiny hardware.
static inline uint8_t normalizeSynthVelocity(uint8_t midiVelocity, bool loudMode) {
    int v = clampInt(static_cast<int>(midiVelocity), 1, 127);
    if (loudMode) return static_cast<uint8_t>(40 + ((v * 80) / 127)); // ~40..120
    return static_cast<uint8_t>(30 + ((v * 70) / 127));               // ~30..100
}

static inline uint8_t normalizeDrumVelocity(uint8_t midiVelocity, bool loudMode) {
    int v = clampInt(static_cast<int>(midiVelocity), 1, 127);
    if (loudMode) return static_cast<uint8_t>(40 + ((v * 85) / 127)); // ~40..125
    return static_cast<uint8_t>(30 + ((v * 70) / 127));               // ~30..100
}
// A drum route is compatible only if the event maps to a playable voice.
// The same decision drives origin, length, destination clearing and writing.
int importedDrumVoice(uint8_t note) {
    switch (note) {
        case 35: case 36: return 0; // Kick
        case 38: case 40: return 1; // Snare
        case 42: case 44: case 54: return 2; // CHat / tambourine
        case 46: case 49: case 57: case 51: case 53: case 59: return 3; // OHat / cymbals
        case 41: case 43: case 50: return 4; // MTom
        case 45: case 47: case 48: return 5; // HTom
        case 37: case 56: return 6; // Rim / cowbell
        case 39: return 7; // Clap
        default: return -1;
    }
}

// Use exactly the same nearest sixteenth for the track preview and import.
// A note right on bar 2 (or rounded onto it) must be selectable in the UI.
uint32_t importStep(uint32_t ticks, uint16_t division) {
    const uint32_t ppq = division < 4 ? 4u : division;
    return static_cast<uint32_t>((uint64_t(ticks) * 4u + ppq / 2u) / ppq);
}

uint8_t routeBits(bool a, bool b, bool drums) {
    using namespace SongPatternMaterializer;
    return (a ? kSynthAMask : 0) | (b ? kSynthBMask : 0) | (drums ? kDrumsMask : 0);
}
} // namespace

MidiImporter::MidiImporter(MiniAcid& engine) : engine_(engine) {}

bool MidiImporter::hasMaterial(SongTrack track) const {
    return (materialTracks_ & SongPatternMaterializer::maskForTrack(track)) != 0;
}

MidiImporter::Error MidiImporter::findFreeBlock(const std::string& path, const ImportSettings& settings, int& first) {
    first = -1;
    return processFile(path, settings, &first);
}

MidiImporter::Error MidiImporter::importFile(const std::string& path, const ImportSettings& settings) {
    Serial.printf("[MidiImporter] importFile: %s\n", path.c_str());
    return processFile(path, settings, nullptr);
}

MidiImporter::Error MidiImporter::processFile(const std::string& path, const ImportSettings& settings, int* first) {
    cachedPageIndex_ = -1;
    lastImportedPatternIdx_ = -1;
    plannedBars_ = 0;
    materialTracks_ = 0;
    if (settings.targetPatternIndex < 0 || settings.targetPatternIndex >= kMaxPatterns ||
        settings.sourceStartBar < 0 || settings.sourceLengthBars < 0 ||
        settings.sourceLengthBars > kMaxPatterns || settings.startStepOffset < 0) {
        return Error::InvalidRange;
    }
    if (!SD.exists(path.c_str())) return Error::FileNotFound;

    File file = SD.open(path.c_str(), FILE_READ);
    if (!file) return Error::FileNotFound;

    auto& sceneManager = engine_.sceneManager();
    const int originalPageIndex = sceneManager.currentPageIndex();
    Error err = parseFile(file, settings, first);
    const bool finalPageSaved = saveCacheToPage();

    bool originalPageRestored = true;
    if (sceneManager.currentPageIndex() != originalPageIndex) {
        sceneManager.setPage(originalPageIndex);
        originalPageRestored = sceneManager.currentPageIndex() == originalPageIndex;
    }

    file.close();

    if (err == Error::None && (!finalPageSaved || !originalPageRestored)) {
        Serial.printf("[MidiImporter] page persistence failed: save=%d restore=%d\n",
                      finalPageSaved ? 1 : 0, originalPageRestored ? 1 : 0);
        return Error::ReadError;
    }
    return err;
}

// ---------------------------------------------------------------------------
// scanFile — lightweight per-channel statistics without importing
// ---------------------------------------------------------------------------
MidiImporter::ScanResult MidiImporter::scanFile(const std::string& path) {
    ScanResult result;
    File file = SD.open(path.c_str(), FILE_READ);
    if (!file) return result;

    char magic[4];
    if (file.readBytes(magic, 4) != 4 || memcmp(magic, "MThd", 4) != 0) {
        file.close(); return result;
    }
    uint32_t headerSize = 0;
    if (!readBE32(file, headerSize)) { file.close(); return result; }
    if (headerSize < 6) { file.close(); return result; }
    if (!readBE16(file, result.format))    { file.close(); return result; }
    if (!readBE16(file, result.numTracks)) { file.close(); return result; }
    if (!readBE16(file, result.division))  { file.close(); return result; }
    if (result.division == 0 || (result.division & 0x8000)) { file.close(); return result; }
    if (headerSize > 6) {
        file.seek(file.position() + (headerSize - 6));
    }

    uint32_t fileSize = file.size();
    int currentTrackChannel = -1; // for track name→channel mapping

    int tracksParsed = 0;
    while (file.position() + 8 <= fileSize) {
        if (file.readBytes(magic, 4) != 4) break;
        uint32_t chunkSize = 0;
        if (!readBE32(file, chunkSize)) break;
        uint32_t chunkEnd = file.position() + chunkSize;
        if (chunkEnd > fileSize) break;

        if (memcmp(magic, "MTrk", 4) != 0) {
            file.seek(chunkEnd);
            continue;
        }
        tracksParsed++;
        if (tracksParsed > 128) break;

        uint32_t absoluteTicks = 0;
        uint8_t lastStatus = 0;
        currentTrackChannel = -1;

        while (file.position() < chunkEnd) {
            uint32_t bytesRead = 0;
            uint32_t deltaTime = 0;
            if (!readVarLen(file, deltaTime, bytesRead)) break;
            if (deltaTime > UINT32_MAX - absoluteTicks) return ScanResult{};
            absoluteTicks += deltaTime;

            int status = file.read();
            if (status < 0) break;

            if (!(status & 0x80)) {
                if (lastStatus < 0x80 || lastStatus >= 0xF0) break;
                file.seek(file.position() - 1);
                status = lastStatus;
            } else {
                if (status < 0xF0) lastStatus = (uint8_t)status;
            }

            uint8_t msgType = status & 0xF0;
            uint8_t channel = status & 0x0F; // 0-indexed

            if (msgType == 0x80 || msgType == 0x90) {
                uint8_t note = 0, velocity = 0;
                if (!readU8(file, note)) break;
                if (!readU8(file, velocity)) break;
                if (msgType == 0x90 && velocity > 0) {
                    auto& ci = result.channels[channel];
                    ci.noteCount++;
                    if (note < ci.minNote) ci.minNote = note;
                    if (note > ci.maxNote) ci.maxNote = note;
                    {
                        const uint32_t barIdx = importStep(absoluteTicks, result.division) / 16u;
                        if (barIdx < 32u) ci.barMask |= (1u << barIdx);
                        if (static_cast<int>(barIdx) >= result.estimatedBars) {
                            result.estimatedBars = static_cast<int>(barIdx) + 1;
                        }
                    }
                    result.totalNotes++;
                    if (currentTrackChannel < 0) currentTrackChannel = channel;
                }
            } else if (msgType == 0xC0) {
                uint8_t prog = 0;
                if (readU8(file, prog)) {
                    if (result.channels[channel].program == 255) {
                        result.channels[channel].program = prog;
                    }
                }
            } else if (msgType == 0xA0 || msgType == 0xB0 || msgType == 0xE0) {
                uint8_t tmp; readU8(file, tmp); readU8(file, tmp);
            } else if (msgType == 0xD0) {
                uint8_t tmp; readU8(file, tmp);
            } else if (status == 0xFF) {
                uint8_t metaType = 0;
                if (!readU8(file, metaType)) break;
                uint32_t metaLen = 0;
                if (!readVarLen(file, metaLen, bytesRead)) break;
                if (metaType == 0x03 && metaLen > 0) {
                    // Track Name — read up to 15 chars
                    int tgtCh = (currentTrackChannel >= 0) ? currentTrackChannel : (tracksParsed - 1);
                    if (tgtCh >= 0 && tgtCh < 16 && result.channels[tgtCh].trackName[0] == '\0') {
                        int readLen = (metaLen < 15) ? metaLen : 15;
                        file.readBytes(result.channels[tgtCh].trackName, readLen);
                        result.channels[tgtCh].trackName[readLen] = '\0';
                        if (metaLen > (uint32_t)readLen) file.seek(file.position() + (metaLen - readLen));
                    } else {
                        file.seek(file.position() + metaLen);
                    }
                } else if (metaType == 0x2F) { // End of Track
                    file.seek(file.position() + metaLen);
                    file.seek(chunkEnd);
                    break;
                } else {
                    file.seek(file.position() + metaLen);
                }
            } else if (status == 0xF0 || status == 0xF7) {
                uint32_t sysexLen = 0;
                if (!readVarLen(file, sysexLen, bytesRead)) break;
                file.seek(file.position() + sysexLen);
            } else if (status == 0xF1 || status == 0xF3) {
                uint8_t tmp; readU8(file, tmp);
            } else if (status == 0xF2) {
                uint8_t tmp; readU8(file, tmp); readU8(file, tmp);
            }
            // else: system realtime, no payload
        }
        if (file.position() != chunkEnd) file.seek(chunkEnd);
    }
    file.close();

    // Compute summary
    for (int i = 0; i < 16; i++) {
        if (result.channels[i].used()) result.usedChannels++;
    }
    result.valid = (tracksParsed > 0 && result.totalNotes > 0);
    return result;
}

std::string MidiImporter::getErrorString(Error error) const {
    switch (error) {
        case Error::None: return "Success";
        case Error::FileNotFound: return "File not found";
        case Error::InvalidFormat: return "Invalid MIDI format";
        case Error::UnsupportedType: return "Unsupported MIDI type (use 0 or 1)";
        case Error::ReadError: return "Read or save error";
        case Error::NoNotesFound: return "No compatible routed notes";
        case Error::InvalidRange: return "Range does not fit";
        case Error::NoFreeSpace: return "No free space";
        case Error::TargetOccupied: return "Target occupied";
        default: return "Unknown error";
    }
}

MidiImporter::Error MidiImporter::parseFile(File& file, const ImportSettings& settings, int* first) {
    if ((settings.synthAMask | settings.synthBMask | settings.drumMask) == 0) {
        return Error::NoNotesFound;
    }

    char magic[4];
    if (file.readBytes(magic, 4) != 4 || memcmp(magic, "MThd", 4) != 0) {
        return Error::InvalidFormat;
    }

    uint32_t headerSize = 0;
    if (!readBE32(file, headerSize)) return Error::ReadError;
    if (headerSize < 6) return Error::InvalidFormat;

    MidiHeader header;
    if (!readBE16(file, header.format)) return Error::ReadError;
    if (!readBE16(file, header.numTracks)) return Error::ReadError;
    if (!readBE16(file, header.division)) return Error::ReadError;

    if (header.format > 1) return Error::UnsupportedType;
    if (header.division & 0x8000) return Error::UnsupportedType; // SMPTE not supported
    if (header.division == 0) return Error::InvalidFormat;
    if (header.numTracks == 0 || header.numTracks > 64) return Error::InvalidFormat;

    // Skip remaining header if any
    uint32_t fileSize = file.size();
    if (headerSize > 6) {
        uint32_t skip = headerSize - 6;
        if (skip > fileSize - file.position() || !file.seek(file.position() + skip)) return Error::ReadError;
    }

    bool importRegionCleared = false;
    bool notesImported = false;
    int64_t firstRoutedStep = -1;
    const int64_t sourceStartSteps = static_cast<int64_t>(settings.sourceStartBar) * 16 +
                                     settings.startStepOffset;
    const int sourceLengthSteps = settings.sourceLengthBars * 16;

    // Streaming passes keep RAM independent of song length. Tracks need not
    // start together. Find the global origin, measure the exact compatible
    // slice, then replay only after validating every destination page.
    enum class Pass { Origin, Measure, Write };
    const uint32_t firstTrackPos = file.position();
    for (Pass pass : {Pass::Origin, Pass::Measure, Pass::Write}) {
    if (pass == Pass::Measure) {
        if (firstRoutedStep < 0) return Error::NoNotesFound;
        firstRoutedStep -= firstRoutedStep % 16;
    }
    if (pass == Pass::Write) {
        if (!materialTracks_) return Error::NoNotesFound;
        if (settings.sourceLengthBars) plannedBars_ = settings.sourceLengthBars;
        if (plannedBars_ > kMaxPatterns - settings.targetPatternIndex ||
            (settings.confirmedBars && settings.confirmedBars != plannedBars_)) {
            return Error::InvalidRange;
        }
        const auto tracks = routeBits(settings.synthAMask, settings.synthBMask, settings.drumMask);
        int freeSlot = -1;
        if (!PatternPlacement::inspect(engine_.sceneManager(), settings.targetPatternIndex,
                                       plannedBars_, tracks, first != nullptr, freeSlot)) {
            return Error::ReadError;
        }
        if (first) {
            *first = freeSlot;
            return freeSlot >= 0 ? Error::None : Error::NoFreeSpace;
        }
        if (settings.requireEmpty && freeSlot < 0) return Error::TargetOccupied;
    }
    if (pass != Pass::Origin && !file.seek(firstTrackPos)) return Error::ReadError;
    int tracksParsed = 0;
    while (file.position() <= fileSize && fileSize - file.position() >= 8) {
        if (file.readBytes(magic, 4) != 4) return Error::ReadError;

        uint32_t chunkSize = 0;
        if (!readBE32(file, chunkSize)) return Error::ReadError;
        if (chunkSize > fileSize - file.position()) return Error::InvalidFormat;
        uint32_t chunkEnd = file.position() + chunkSize;

        if (memcmp(magic, "MTrk", 4) != 0) {
            // Tolerate non-track chunks between tracks.
            if (!file.seek(chunkEnd)) return Error::ReadError;
            continue;
        }
        tracksParsed++;
        if (tracksParsed > header.numTracks) return Error::InvalidFormat;

        uint32_t trackEnd = chunkEnd;
        uint32_t absoluteTicks = 0;
        uint8_t lastStatus = 0;

        while (file.position() < trackEnd) {
            if (file.position() > trackEnd) return Error::InvalidFormat;
            uint32_t bytesRead = 0;
            uint32_t deltaTime = 0;
            if (!readVarLen(file, deltaTime, bytesRead)) return Error::ReadError;
            if (file.position() > trackEnd || deltaTime > UINT32_MAX - absoluteTicks) return Error::InvalidFormat;
            absoluteTicks += deltaTime;

            int status = file.read();
            if (status < 0) return Error::ReadError;
            if (file.position() > trackEnd) return Error::InvalidFormat;

            if (!(status & 0x80)) {
                // Running status
                if (lastStatus < 0x80 || lastStatus >= 0xF0) return Error::InvalidFormat;
                if (!file.seek(file.position() - 1)) return Error::ReadError;
                status = lastStatus;
            } else {
                // Running status is valid only for channel voice messages.
                if (status < 0xF0) lastStatus = static_cast<uint8_t>(status);
            }

            uint8_t msgType = status & 0xF0;
            uint8_t channel = (status & 0x0F) + 1;

            if (msgType == 0x80 || msgType == 0x90) {
                // Note Off or Note On
                if (file.position() + 2 > trackEnd) return Error::InvalidFormat;
                uint8_t note = 0;
                uint8_t velocity = 0;
                if (!readU8(file, note)) return Error::ReadError;
                if (!readU8(file, velocity)) return Error::ReadError;
                if (note >= 128 || velocity >= 128) return Error::InvalidFormat;
                if (msgType == 0x90 && velocity > 0) {
                    const int64_t stepIdx = importStep(absoluteTicks, header.division);
                    const uint16_t mask = 1u << (channel - 1);
                    const bool toA = (settings.synthAMask & mask) != 0;
                    const bool toB = (settings.synthBMask & mask) != 0;
                    const int drumVoice = (settings.drumMask & mask) ? importedDrumVoice(note) : -1;
                    const uint8_t routes = routeBits(toA, toB, drumVoice >= 0);
                    if (!routes) continue;

                    if (pass == Pass::Origin) {
                        if (firstRoutedStep < 0 || stepIdx < firstRoutedStep) firstRoutedStep = stepIdx;
                        continue;
                    }
                    const int64_t adjustedStep = stepIdx - firstRoutedStep - sourceStartSteps;
                    if (adjustedStep < 0 || (sourceLengthSteps && adjustedStep >= sourceLengthSteps)) continue;
                    if (adjustedStep >= kMaxPatterns * 16) return Error::InvalidRange;
                    const int bar = static_cast<int>(adjustedStep / 16);
                    if (pass == Pass::Measure) {
                        if (bar >= plannedBars_) plannedBars_ = bar + 1;
                        materialTracks_ |= routes;
                        continue;
                    }
                    if (bar >= plannedBars_ || (routes & ~materialTracks_)) return Error::InvalidRange;
                    if (settings.overwrite && !importRegionCleared) {
                        if (!clearRange(settings)) return Error::ReadError;
                        importRegionCleared = true;
                    }

                    const int patternIdx = settings.targetPatternIndex + bar;
                    if (!loadPageToCache(songPatternPage(patternIdx))) return Error::ReadError;
                    const int stepInPattern = static_cast<int>(adjustedStep % 16);
                    const int local = patternIdx % kPatternsPerPage;
                    auto& scene = engine_.sceneManager().currentScene();
                    bool importedThisNote = false;
                    auto importSynth = [&](SongTrack track) -> bool {
                        SynthPattern& pat = SongPatternMaterializer::synthPatternAtLocalSlot(scene, track, local);
                        if (!settings.overwrite && pat.steps[stepInPattern].note >= 0) {
                            return true; // Compatible routed note, intentionally preserved.
                        }

                        int safeNote = static_cast<int>(note);
                        while (safeNote < MiniAcid::kMin303Note) safeNote += 12;
                        while (safeNote > MiniAcid::kMax303Note) safeNote -= 12;
                        if (safeNote < MiniAcid::kMin303Note) safeNote = MiniAcid::kMin303Note;

                        // Monophonic synth: a chord keeps only its top note.
                        if (pat.steps[stepInPattern].note >= 0 &&
                            safeNote <= pat.steps[stepInPattern].note) {
                            return true;
                        }

                        uint8_t safeVel = normalizeSynthVelocity(velocity, settings.loudMode);
                        pat.steps[stepInPattern].note = static_cast<int8_t>(safeNote);
                        pat.steps[stepInPattern].accent = false;
                        pat.steps[stepInPattern].velocity = safeVel;
                        return true;
                    };

                    if (toA) importedThisNote = importSynth(SongTrack::SynthA) || importedThisNote;
                    if (toB) importedThisNote = importSynth(SongTrack::SynthB) || importedThisNote;
                    if (drumVoice >= 0) {
                        auto& drums = SongPatternMaterializer::drumPatternAtLocalSlot(scene, local);
                        auto& step = drums.voices[drumVoice].steps[stepInPattern];
                        if (settings.overwrite || !step.hit) {
                            step.hit = true;
                            step.velocity = normalizeDrumVelocity(velocity, settings.loudMode);
                        }
                        importedThisNote = true;
                    }

                    if (importedThisNote) {
                        notesImported = true;
                        if (patternIdx > lastImportedPatternIdx_) lastImportedPatternIdx_ = patternIdx;
                    }
                }
            } else if (msgType == 0xA0 || msgType == 0xB0 || msgType == 0xE0) {
                if (file.position() + 2 > trackEnd) return Error::InvalidFormat;
                uint8_t tmp = 0;
                if (!readU8(file, tmp)) return Error::ReadError;
                if (!readU8(file, tmp)) return Error::ReadError;
            } else if (msgType == 0xC0 || msgType == 0xD0) {
                if (file.position() + 1 > trackEnd) return Error::InvalidFormat;
                uint8_t tmp = 0;
                if (!readU8(file, tmp)) return Error::ReadError;
            } else if (status == 0xFF) {
                // Meta Event
                if (file.position() + 1 > trackEnd) return Error::InvalidFormat;
                uint8_t metaType = 0;
                if (!readU8(file, metaType)) return Error::ReadError;
                uint32_t metaLen = 0;
                if (!readVarLen(file, metaLen, bytesRead)) return Error::ReadError;
                if (file.position() > trackEnd || metaLen > trackEnd - file.position()) return Error::InvalidFormat;
                if (!file.seek(metaType == 0x2F ? trackEnd : file.position() + metaLen)) return Error::ReadError;
            } else if (status == 0xF0 || status == 0xF7) {
                uint32_t sysexLen = 0;
                if (!readVarLen(file, sysexLen, bytesRead)) return Error::ReadError;
                if (file.position() > trackEnd || sysexLen > trackEnd - file.position()) return Error::InvalidFormat;
                if (!file.seek(file.position() + sysexLen)) return Error::ReadError;
            } else if (status == 0xF1 || status == 0xF3) {
                if (file.position() + 1 > trackEnd) return Error::InvalidFormat;
                uint8_t tmp = 0;
                if (!readU8(file, tmp)) return Error::ReadError;
            } else if (status == 0xF2) {
                if (file.position() + 2 > trackEnd) return Error::InvalidFormat;
                uint8_t tmp = 0;
                if (!readU8(file, tmp)) return Error::ReadError;
                if (!readU8(file, tmp)) return Error::ReadError;
            } else if ((status >= 0xF4 && status <= 0xF6) || (status >= 0xF8 && status <= 0xFE)) {
                // System common/realtime bytes with no payload in SMF stream.
            } else {
                return Error::InvalidFormat;
            }
        }

        if (file.position() != trackEnd) return Error::InvalidFormat;
    }
    if (tracksParsed != header.numTracks || file.position() != fileSize) return Error::InvalidFormat;
    }
    if (!notesImported) return Error::NoNotesFound;

    return Error::None;
}

bool MidiImporter::readU8(File& file, uint8_t& out) {
    int value = file.read();
    if (value < 0) return false;
    out = static_cast<uint8_t>(value);
    return true;
}

bool MidiImporter::readVarLen(File& file, uint32_t& value, uint32_t& bytesRead) {
    value = 0;
    bytesRead = 0;
    uint8_t byte = 0;
    do {
        if (!readU8(file, byte)) return false;
        bytesRead++;
        value = (value << 7) | (byte & 0x7F);
    } while ((byte & 0x80) && bytesRead < 4);
    return (byte & 0x80) == 0;
}

bool MidiImporter::readBE32(File& file, uint32_t& out) {
    uint32_t val = 0;
    for (int i = 0; i < 4; ++i) {
        uint8_t byte = 0;
        if (!readU8(file, byte)) return false;
        val = (val << 8) | byte;
    }
    out = val;
    return true;
}

bool MidiImporter::readBE16(File& file, uint16_t& out) {
    uint16_t val = 0;
    for (int i = 0; i < 2; ++i) {
        uint8_t byte = 0;
        if (!readU8(file, byte)) return false;
        val = (val << 8) | byte;
    }
    out = val;
    return true;
}

bool MidiImporter::clearRange(const ImportSettings& settings) {
    using namespace SongPatternMaterializer;
    for (int bar = 0; bar < plannedBars_; ++bar) {
        const int global = settings.targetPatternIndex + bar;
        if (!loadPageToCache(songPatternPage(global))) return false;
        const int local = global % kPatternsPerPage;
        auto& scene = engine_.sceneManager().currentScene();
        for (SongTrack track : {SongTrack::SynthA, SongTrack::SynthB}) {
            if (!hasMaterial(track)) continue;
            for (auto& step : synthPatternAtLocalSlot(scene, track, local).steps) step = SynthStep{};
        }
        if (hasMaterial(SongTrack::Drums)) {
            for (auto& voice : drumPatternAtLocalSlot(scene, local).voices) {
                for (auto& step : voice.steps) step = DrumStep{};
            }
        }
    }
    return true;
}

bool MidiImporter::loadPageToCache(int pageIndex) {
    if (pageIndex == cachedPageIndex_) return true;
    auto& sceneManager = engine_.sceneManager();
    sceneManager.setPage(pageIndex); // Saves previous page and loads requested one.
    cachedPageIndex_ = sceneManager.currentPageIndex();
    return (cachedPageIndex_ == pageIndex);
}

bool MidiImporter::saveCacheToPage() {
    if (cachedPageIndex_ < 0) return true;
    return engine_.sceneManager().saveCurrentPage();
}
