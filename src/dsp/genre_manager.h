#ifndef GENRE_MANAGER_H
#define GENRE_MANAGER_H

#include <stdint.h>

#include "src/dsp/mini_dsp_params.h"

// Persisted values 0..8 remain byte-compatible with existing Scene documents.
// New modes are append-only. Latin remains HARDWARE_PENDING until a production
// rhythm topology has a recorded repository verdict.
enum class GenerativeMode : uint8_t {
    Acid = 0,
    Outrun = 1,
    Darksynth = 2,
    Electro = 3,
    Rave = 4,
    Reggae = 5,
    TripHop = 6,
    Broken = 7,
    Chip = 8,
    House = 9,
    Techno = 10,
    HipHop = 11,
    FunkSoul = 12,
    UkGarage = 13,
    DrumAndBass = 14,
    LoFi = 15
};

static constexpr int kGenerativeModeCount = 16;
using GenreRecipeId = uint8_t;
static constexpr GenreRecipeId kBaseRecipeId = 0;

// Semantic Lo-Fi / Boom-Bap variants. IDs are append-only relative to the
// Stage 13 recipe table; existing recipe IDs 0..11 retain their meaning.
static constexpr GenreRecipeId kClassicChillRecipeId = 12;
static constexpr GenreRecipeId kDrunkenGrooveRecipeId = 13;
static constexpr GenreRecipeId kLoFiHouseRecipeId = 14;
static constexpr GenreRecipeId kMinimalSleepRecipeId = 15;
static constexpr GenreRecipeId kGoldenEraRecipeId = 16;
static constexpr GenreRecipeId kDustyJazzRecipeId = 17;
// 0.9.18 Drum & Bass poles (docs/superpowers/plans/2026-10-09-0918-dnb-genre-spec.md):
// one two-step core, four ways to play it. Append-only like the IDs above.
static constexpr GenreRecipeId kDnbAtmosRecipeId = 18;   // Goldie / LTJ Bukem
static constexpr GenreRecipeId kDnbFunkRecipeId = 19;    // Roni Size / Reprazent
static constexpr GenreRecipeId kDnbDanceRecipeId = 20;   // Pendulum / Sub Focus
static constexpr GenreRecipeId kDnbNeuroRecipeId = 21;   // Noisia
// Genre-lab stage 4 (docs/superpowers/plans/2026-12-08-genre-lab-stage4-generator.md):
// House whose drums come from the corpus profile header (kick and swing measured,
// snare/hats genre priors). Bass and Synth B stay the House idioms. Append-only.
static constexpr GenreRecipeId kHouseCorpusRecipeId = 22;
// Genre-lab Techno (2026-12-09): drums from genre-knowledge tables (the corpus kick was not
// measurable: PR #526, docs/design/2026-12-09-genre-lab-positive-control.md). Bass and Synth B
// stay the Techno idioms. Append-only.
static constexpr GenreRecipeId kTechnoCorpusRecipeId = 23;
// Genre-lab Rave (2026-12-09): drums from genre-knowledge tables; Rave has no bass/lead idiom,
// so bass and Synth B come from the Rave route as for BASE. Append-only.
static constexpr GenreRecipeId kRaveCorpusRecipeId = 24;
// Genre-lab Acid (2026-12-09): drums from genre-knowledge tables; bass and Synth B stay the
// Acid idioms as for BASE. Append-only.
static constexpr GenreRecipeId kAcidCorpusRecipeId = 25;
// Genre-lab Electro (2026-12-09): drums from genre-knowledge tables; bass and Synth B stay the
// Electro idiom. Append-only.
static constexpr GenreRecipeId kElectroCorpusRecipeId = 26;
// Genre-lab DnB (2026-12-09): drums from genre-knowledge tables instead of the two-step grammar;
// bass and Synth B stay the DnB BASE idiom (Dance pole). Append-only.
static constexpr GenreRecipeId kDnbCorpusRecipeId = 27;
// Genre-lab Darksynth (2026-12-09): drums from genre-knowledge tables; bass and Synth B keep
// the Darksynth idiom of BASE. Append-only.
static constexpr GenreRecipeId kDarksynthCorpusRecipeId = 28;
// Genre-lab Corpus 29..37 (2026-12-09): one drums-only Corpus recipe per remaining mode. Each
// seeds generation exactly like BASE of its own mode (GenreCatalog::generationSeedRecipe), so
// bass, harmony and Synth B are those of BASE; until a genre adds its table-driven drums the
// recipe renders exactly as BASE. Append-only.
static constexpr GenreRecipeId kOutrunCorpusRecipeId = 29;    // GenerativeMode::Outrun (1)
static constexpr GenreRecipeId kReggaeCorpusRecipeId = 30;    // GenerativeMode::Reggae (5)
static constexpr GenreRecipeId kTripHopCorpusRecipeId = 31;   // GenerativeMode::TripHop (6)
static constexpr GenreRecipeId kBrokenCorpusRecipeId = 32;    // GenerativeMode::Broken (7)
static constexpr GenreRecipeId kChipCorpusRecipeId = 33;      // GenerativeMode::Chip (8)
static constexpr GenreRecipeId kHipHopCorpusRecipeId = 34;    // GenerativeMode::HipHop (11)
static constexpr GenreRecipeId kFunkSoulCorpusRecipeId = 35;  // GenerativeMode::FunkSoul (12)
static constexpr GenreRecipeId kUkGarageCorpusRecipeId = 36;  // GenerativeMode::UkGarage (13)
static constexpr GenreRecipeId kLoFiCorpusRecipeId = 37;      // GenerativeMode::LoFi (15)
// Genre-lab "Corpus+" 38..39 (2026-12-10): the Corpus drums of the same press (36 / 33) and
// bass + Synth B from cell tables written as chord functions of the current harmony
// (docs/design/2026-12-10-genre-lab-synths-ukg-chip.md). Each seeds like BASE of its own mode,
// as Corpus does, so harmony and drums are those of Corpus. Append-only.
static constexpr GenreRecipeId kUkGarageCorpusPlusRecipeId = 38;  // GenerativeMode::UkGarage (13)
static constexpr GenreRecipeId kChipCorpusPlusRecipeId = 39;      // GenerativeMode::Chip (8)
// Corpus+ 40..43 (2026-12-11): drums of Corpus 37 / 31 / 34 / 29, Synth B as one phrase line
// (docs/superpowers/plans/2026-12-11-lofi-corpus-plus.md).
static constexpr GenreRecipeId kLoFiCorpusPlusRecipeId = 40;      // GenerativeMode::LoFi (15)
static constexpr GenreRecipeId kTripHopCorpusPlusRecipeId = 41;   // GenerativeMode::TripHop (6)
static constexpr GenreRecipeId kHipHopCorpusPlusRecipeId = 42;    // GenerativeMode::HipHop (11)
static constexpr GenreRecipeId kOutrunCorpusPlusRecipeId = 43;    // GenerativeMode::Outrun (1)

struct GenerativeParams {
    int minNotes = 4;
    int maxNotes = 8;
    int minOctave = 36;
    int maxOctave = 60;

    float slideProbability = 0.10f;
    float accentProbability = 0.25f;
    float gateLengthMultiplier = 0.50f;

    float swingAmount = 0.0f;
    float microTimingAmount = 0.0f;

    int velocityMin = 80;
    int velocityMax = 110;

    bool preferDownbeats = true;
    bool allowRepeats = true;
    float rootNoteBias = 0.40f;
    float ghostProbability = 0.05f;
    float chromaticProbability = 0.0f;

    bool sparseKick = false;
    bool sparseHats = false;
    bool noAccents = false;
    float fillProbability = 0.15f;

    float drumSyncopation = 0.0f;
    bool drumPreferOffbeat = false;
    int drumVoiceCount = 8;
};

// === GROOVE RECIPE (legacy compact adapter; full generation uses GenerativeParams)
struct GrooveRecipe {
    uint8_t stepsPerBar = 16;
    uint8_t swingPercent = 50;
    float gateLengthRatio = 0.5f;
    float densityMin = 0.25f;
    float densityMax = 0.75f;
    uint8_t velMin = 60;
    uint8_t velMax = 127;
    uint16_t swingMask = 0;
    bool sparseKick = false;
    bool noAccents = false;
    bool preferDownbeats = true;
};

struct GenreTimbre {
    float osc;
    float cutoff;
    float resonance;
    float envAmount;
    float envDecay;
};

struct GenreBehavior {
    uint16_t stepMask;
    uint8_t motifLength;
    uint8_t preferredScale;
    bool useMotif;
    bool allowChromatic;
    bool forceOctaveJump;
    bool avoidClusters;
    GenreTimbre timbre;
};

extern const GenerativeParams kGenerativePresets[kGenerativeModeCount];

class SceneManager;
struct GenreSettings;
struct DrumGenreTemplate;

namespace GenreCatalog {

// The mode a Corpus recipe 29..37 or a Corpus+ recipe 38..43 belongs to (each seeds like BASE of
// that mode), or kGenerativeModeCount for any other recipe.
constexpr uint8_t seedsLikeBaseCorpusMode(GenreRecipeId recipe) {
    if (recipe == kHouseCorpusRecipeId) return static_cast<uint8_t>(GenerativeMode::House);
    return recipe == kOutrunCorpusRecipeId     ? static_cast<uint8_t>(GenerativeMode::Outrun)
           : recipe == kReggaeCorpusRecipeId   ? static_cast<uint8_t>(GenerativeMode::Reggae)
           : recipe == kTripHopCorpusRecipeId  ? static_cast<uint8_t>(GenerativeMode::TripHop)
           : recipe == kBrokenCorpusRecipeId   ? static_cast<uint8_t>(GenerativeMode::Broken)
           : recipe == kChipCorpusRecipeId     ? static_cast<uint8_t>(GenerativeMode::Chip)
           : recipe == kHipHopCorpusRecipeId   ? static_cast<uint8_t>(GenerativeMode::HipHop)
           : recipe == kFunkSoulCorpusRecipeId ? static_cast<uint8_t>(GenerativeMode::FunkSoul)
           : recipe == kUkGarageCorpusRecipeId ? static_cast<uint8_t>(GenerativeMode::UkGarage)
           : recipe == kLoFiCorpusRecipeId     ? static_cast<uint8_t>(GenerativeMode::LoFi)
           : recipe == kUkGarageCorpusPlusRecipeId ? static_cast<uint8_t>(GenerativeMode::UkGarage)
           : recipe == kChipCorpusPlusRecipeId     ? static_cast<uint8_t>(GenerativeMode::Chip)
           : recipe == kLoFiCorpusPlusRecipeId     ? static_cast<uint8_t>(GenerativeMode::LoFi)
           : recipe == kTripHopCorpusPlusRecipeId  ? static_cast<uint8_t>(GenerativeMode::TripHop)
           : recipe == kHipHopCorpusPlusRecipeId   ? static_cast<uint8_t>(GenerativeMode::HipHop)
           : recipe == kOutrunCorpusPlusRecipeId   ? static_cast<uint8_t>(GenerativeMode::Outrun)
                                               : static_cast<uint8_t>(kGenerativeModeCount);
}

// The recipe that seeds generation. A drums-only recipe (House 22, Rave 24: Rave has no bass/lead idiom,
// so the route itself writes bass and Synth B; Corpus 29..37 in their own mode) seeds exactly
// like BASE, so bass and Synth B stay those of BASE while the drums come from its own tables.
constexpr GenreRecipeId generationSeedRecipe(uint8_t generativeMode, GenreRecipeId recipe) {
    return (generativeMode == static_cast<uint8_t>(GenerativeMode::Rave) && recipe == kRaveCorpusRecipeId) ||
                   (seedsLikeBaseCorpusMode(recipe) < kGenerativeModeCount &&
                    seedsLikeBaseCorpusMode(recipe) == generativeMode)
               ? kBaseRecipeId
               : recipe;
}

// The genre-lab recipes ("Corpus" 22..37 and "Corpus+" 38 on in code and docs; on screen each has a
// musical name) stand first in the RECIPE list of their genre.
constexpr bool recipeListedFirst(GenreRecipeId recipe) { return recipe >= kHouseCorpusRecipeId; }

uint8_t recipeCount();
const char* recipeName(GenreRecipeId id);
const char* generativeModeName(GenerativeMode mode);

GrooveboxMode grooveboxModeForRecipe(GenreRecipeId id,
                                     GenerativeMode fallbackMode);
GrooveboxMode grooveboxModeForGenerative(GenerativeMode mode);

GenerativeParams compiledGenerativeParams(const GenreSettings& settings);
const DrumGenreTemplate* drumTemplateOverride(const GenreSettings& settings);
GenreBehavior behavior(const GenreSettings& settings);
GrooveRecipe grooveRecipe(const GenreSettings& settings);

}  // namespace GenreCatalog

class GenreSceneView {
public:
    using PendingCommitHook = bool (*)(SceneManager&);

    explicit GenreSceneView(SceneManager& scenes) : scenes_(scenes) {}

    void setGenerativeMode(GenerativeMode mode);
    void setRecipe(GenreRecipeId recipe);
    void setMorphTarget(GenreRecipeId target);
    void setMorphAmount(uint8_t amount);

    void cycleGenerative(int direction = 1);
    void cycleRecipe(int direction = 1);

    GenerativeMode generativeMode() const;
    GenreRecipeId recipe() const;
    GenreRecipeId morphTarget() const;
    uint8_t morphAmount() const;

    GenerativeParams getGenerativeParams() const {
        return getCompiledGenerativeParams();
    }
    GenerativeParams getCompiledGenerativeParams() const;
    GrooveRecipe getGrooveRecipe() const;
    const DrumGenreTemplate* drumTemplateOverride() const;
    GenreBehavior getBehavior() const;

    // Compatibility bridge for MiniAcid's existing BAR_START hook. The old
    // pending-recipe owner was removed; 0.9.9-C installs a bounded ACTIVATE
    // callback here. Persistent COMMIT has already completed on the control
    // side. Returning false prevents the legacy audio-thread regeneration path.
    void setPendingCommitHook(PendingCommitHook hook) { pendingCommitHook_ = hook; }
    bool commitPendingRecipe() {
        if (pendingCommitHook_ != nullptr) pendingCommitHook_(scenes_);
        return false;
    }

    static const char* generativeModeName(GenerativeMode mode) {
        return GenreCatalog::generativeModeName(mode);
    }
    static const char* recipeName(GenreRecipeId id) {
        return GenreCatalog::recipeName(id);
    }
    static uint8_t recipeCount() {
        return GenreCatalog::recipeCount();
    }
    static GrooveboxMode grooveboxModeForRecipe(
            GenreRecipeId id, GenerativeMode fallbackMode) {
        return GenreCatalog::grooveboxModeForRecipe(id, fallbackMode);
    }
    static GrooveboxMode grooveboxModeForGenerative(GenerativeMode mode) {
        return GenreCatalog::grooveboxModeForGenerative(mode);
    }

private:
    GenreSettings& settings();
    const GenreSettings& settings() const;

    inline static PendingCommitHook pendingCommitHook_ = nullptr;
    SceneManager& scenes_;
};

using GenreManager = GenreSceneView;

struct GenrePreset {
    const char* name;
    GenerativeMode generative;
    GenreRecipeId recipe;
};

extern const GenrePreset kGenrePresets[6];
static constexpr int kGenrePresetCount = 6;

#endif  // GENRE_MANAGER_H
