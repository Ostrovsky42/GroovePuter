#include "legacy_generation_fixture.h"
#include "src/state/generation_shape_state.h"
#include <cassert>
#include <cstdio>
#include <cstring>

#include "src/dsp/miniacid_engine.h"

#include "platform_sdl/scene_storage_sdl.h"
#include "src/dsp/generated_phrase_song.h"
#include "src/state/take_reroll_session.h"
#include "src/input/musical_event_queue.h"
#include <vector>
#include <set>
#include "src/generation/migration/step_chord_builder.h"

SerialMock Serial;
SDMock SD;

namespace {
constexpr auto kGuard = [](auto&& fn) { fn(); };
constexpr float kSampleRate = 44100.0f;

struct Fixture {
  SceneStorageSdl storage;
  MiniAcid engine{kSampleRate, &storage};
  Fixture() {
    assert(PatternPagingService::setProjectName("take-reroll"));
    assert(PatternPagingService::clearProjectPages());
    engine.init();
    engine.setSongMode(false);
    auto& scene = engine.sceneManager().currentScene();
    scene.genre.generativeMode = static_cast<uint8_t>(GenerativeMode::Techno);
    scene.genre.recipe = 0;
    scene.genre.harmonicAuto = false;
    scene.genre.harmonicStrategy = 0;
    scene.genre.rhythmSelectionMode = static_cast<uint8_t>(
        GroovePuterRhythm::RhythmSelectionMode::Manual);
    scene.genre.rhythmArchetypeId = 404;
    scene.activeSongSlot = 0;
    scene.songs[0] = Song{};
    scene.songs[1] = Song{};
    scene.feel.patternBars = 1;
    engine.genreManager().setGenerativeMode(GenerativeMode::Techno);
    engine.genreManager().setRecipe(0);
    GroovePuterState::setGenerationLevel(
        GroovePuterRhythm::RealizationLevel::P2Variation);
  }
};

using namespace GeneratedPhraseSong;
}
using namespace GeneratedPhraseSong;
using namespace GroovePuterRhythm;
using S = TakeRerollStatus;
unsigned mask(const DrumPatternSet& d,int v){
  unsigned m=0;
  for(int i=0;i<16;i++) if(d.voices[v].steps[i].hit) m|=1u<<i;
  return m;
}
int kit(const DrumPatternSet& d){
  unsigned c=mask(d,2),o=mask(d,3);
  assert(!(c&o));
  const auto& p=gp::genre_lab::kHouseBasePriors;
  for(int i=0;i<p.hatKitCount;i++)if(c==p.hatKits[i].closedMask && o==p.hatKits[i].openMask)return i;
  return 9;
}
static void configureHouse(MiniAcid& e, int recipe, int graph, int depth, int seed) {
  auto& scene=e.sceneManager().currentScene();
  scene.genre={};
  e.genreManager().setGenerativeMode(GenerativeMode::House);
  e.genreManager().setRecipe(recipe);
  e.modeManager().setGenerationSeed(seed);
  scene.genre.generativeMode=9;
  scene.genre.recipe=recipe;
  scene.genre.harmonicAuto=false;
  scene.genre.harmonicStrategy=graph;
  scene.genre.rhythmSelectionMode=static_cast<uint8_t>(RhythmSelectionMode::Auto);
  scene.generatorParams.scaleRoot=0;
  scene.generatorParams.scale=static_cast<ScaleType>(kScaleMinor);
  GroovePuterState::setGenerationLevel(static_cast<RealizationLevel>(depth));
  GroovePuterState::setGenerationLiveliness(GroovePuterState::GenerationLiveliness::Normal);
}

static void growAfterDraft(int graph) {
  Fixture f;
  auto& e = f.engine;
  auto& scene = e.sceneManager().currentScene();
  configureHouse(e, kHouseCorpusRecipeId, graph, int(RealizationLevel::P3Transformation), 1);
  // Reserve room for the P3 source, the scratch draft and both GROW sections.
  for (int b = 0; b < kBankCount; ++b) {
    scene.synthABanks[b] = {};
    scene.synthBBanks[b] = {};
    scene.drumBanks[b] = {};
  }
  for (auto& voice : scene.materialSlots)
    for (auto& slot : voice) slot = {};
  e.setBpm(122.0f);
  GroovePuterState::resetGenerationAttemptState();
  assert(GeneratedPhraseSong::generate(e, 4, 0, kGuard).status == LifecycleStatus::CommittedNow);
  assert(e.generatedPhraseRecipe());
  const int source = e.generatedPhraseRecipe()->firstLocalSlot;
  const auto original = scene;
  GroovePuterMaterial::TakeRerollSession draft{};
  assert(beginTakeDraft(e, draft, scene.genre, kGuard) == S::Applied);
  assert(rerollOpenTakeCells(e, draft, 0xfff, kGuard) == S::Applied);

  // Reject the final bar after the earlier bars have already been auditioned.
  // No partial publish or consumed draw may survive a failed request.
  draft.bars[3].recipe = kTechnoCorpusRecipeId + 1;
  const auto before = draft;
  const auto staged = scene;
  assert(rerollOpenTakeCells(e, draft, 0xfff, kGuard) == S::IncompatibleRecipe);
  assert(!memcmp(before.rerollOrdinal, draft.rerollOrdinal, sizeof before.rerollOrdinal));
  assert(draft.sceneRevision == before.sceneRevision);
  for (int bar = 0; bar < 4; ++bar) {
    const int slot = before.recipe.firstLocalSlot + bar;
    assert(GroovePuterMaterial::slotContentToken(staged, slot) ==
           GroovePuterMaterial::slotContentToken(scene, slot));
  }
  discardTakeDraft(e, draft, kGuard);
  assert(!draft.active && e.draftFirstSlot() < 0);
  assert(!memcmp(&original.songs[0], &scene.songs[0], sizeof(Song)));

  // GROW consumes the verified P3 source in SONG, never the scratch draft.
  const auto cycle = generateCycle(e, kGuard);
  if (cycle.status != CycleStatus::CommittedNow)
    fprintf(stderr, "GROW graph=%d status=%d\n", graph, int(cycle.status));
  assert(cycle.status == CycleStatus::CommittedNow);
  assert((cycle.bars == 4 || cycle.bars == 8) && scene.songs[0].length == 4 + cycle.bars);
  for (int bar = 0; bar < 4; ++bar) {
    assert(GroovePuterMaterial::slotContentToken(original, source + bar) ==
           GroovePuterMaterial::slotContentToken(scene, source + bar));
    assert(!memcmp(&original.songs[0].positions[bar], &scene.songs[0].positions[bar],
                   sizeof(SongPosition)));
  }
  assert(undoLastGeneratedPhrase(e, kGuard) == GroovePuterUndo::UndoResult::Restored);
  assert(!memcmp(&original.songs[0], &scene.songs[0], sizeof(Song)));
}

void audit(int recipe, int graph, int depth, int seed, unsigned open, bool placed) {
  Fixture f;
  auto& e=f.engine;
  auto& scene=e.sceneManager().currentScene();
  configureHouse(e, recipe, graph, depth, seed);
  GroovePuterMaterial::TakeRerollSession draft{};
  if(placed){
    auto result=GeneratedPhraseSong::generate(e,4,0,kGuard);
    assert(result.status==LifecycleStatus::CommittedNow);
    assert(beginTakeReroll(e,draft)==S::Applied);
  } else assert(beginTakeDraft(e,draft,scene.genre,kGuard)==S::Applied);
  const auto& rec=draft.recipe;
  assert(rec.genre.generativeMode==9 && rec.genre.recipe==recipe && rec.genre.harmonicStrategy==graph);
  const auto initial=scene;
  auto start=draft;
  GroovePuterHarmony::PreparedGraphHarmony harmony{};
  GroovePuterHarmony::PreparedPhraseGraphMetadata metadata{};
  PhraseExecutionStatus failure{};
  if(graph && placed) {
    GroovePuterHarmony::SongHarmonicState state{};
    assert(loadGraphSongHarmonicStateAt(e,scene,rec.songSlot,rec.songStart,4,state));
    harmony=state.harmony;
  } else if(graph)assert(GeneratedPhraseP1R::prepareGraphRoute(e,scene,rec.genre,4,rec.materialization.generationAttemptOrdinal,
          nullptr,nullptr,nullptr,harmony,metadata,failure));
  PreparedPhraseExecution exe{};
  PhraseExecutionScratch scratch{};
  assert(preparePhraseExecution(rec.genre,rec.materialization,rec.phraseGenerationIdentity,4,scratch,exe,
      graph?&harmony:nullptr)==PhraseExecutionStatus::Ready);
  GenreIdiom::StepChords chords[4]{};
  int bounds=0;
  for(int bar=0;bar<4;bar++){
    auto result=materializePreparedPhraseBar(exe,bar,bar,scratch.drums,scratch.synthA,scratch.synthB,graph?&harmony:nullptr);
    assert(result.status==StrongRhythmMigrationStatus::Applied);
    const auto& clock=exe.harmonicClock.bars[bar];
    assert(step_chords::build(graph?&harmony:nullptr,clock.eventRange.firstOrdinal,clock.harmonicRhythm,
      result.harmonicProgression,rec.materialization.rootPitchClass,rec.materialization.scaleTypeValue,chords[bar]));
    for(int s=1;s<16;s++)bounds+=chords[bar].steps[s-1].chordPcs!=chords[bar].steps[s].chordPcs;
  }
  std::set<int> kits[4],first[4]; int bad=0,wrongties=0,miss=0,no=0;
  if(open==0xf00)draft.onBars=0x7;
  unsigned active=open&draft.enabledCells();
  printf("placed%d r%d g%d p%d seed%d open%x ",placed,recipe,graph,depth+1,seed,open);
  for(int draw=0;draw<25;draw++){
    const auto previous = draft;
    if(draw){
      auto st=rerollOpenTakeCells(e,draft,open,kGuard);
      if(st==S::NoVariation)no++;
      else assert(st==S::Applied);
    }
    for(int bar=0;bar<4;bar++){
      int slot=rec.firstLocalSlot+bar,b=slot/Bank<SynthPattern>::kPatterns,i=slot%Bank<SynthPattern>::kPatterns;
      auto& d=scene.drumBanks[b].patterns[i];
      const auto& a=scene.synthABanks[b].patterns[i];
      const auto& z=scene.synthBBanks[b].patterns[i];
      // Rebuild B from the published draw number and the actual rhythm
      // section. The last candidate auditioned need not be the winner.
      const uint32_t ordinal = draft.rerollOrdinal[8 + bar];
      if (!placed && ordinal != previous.rerollOrdinal[8 + bar]) {
        uint16_t bass = 0;
        for (int step = 0; step < SynthPattern::kSteps; ++step)
          if (a.steps[step].note >= 0) bass |= 1u << step;
        const auto variation = (ordinal + bar) % 4
            ? DraftVariation::Profile : DraftVariation::Template;
        const auto replay = materializePreparedPhraseBar(
            exe, bar, songPatternFromPageBankIndex(rec.pageIndex, b, i),
            scratch.drums, scratch.synthA, scratch.synthB, graph ? &harmony : nullptr,
            ordinal, &d, &bass, draft.bars[bar].lively, variation);
        assert(replay.status == StrongRhythmMigrationStatus::Applied);
        // Octave placement follows the draw. Recompute it from the real
        // neighbours (including KEEP and disabled bars) before byte replay.
        GenreIdiom::lead_register::Edges edges[4]{};
        constexpr int count = Bank<SynthPattern>::kPatterns;
        for (int j = 0; j < 4; ++j) {
          if (j == bar || !(draft.onBars & (1u << j))) continue;
          const int slot = rec.firstLocalSlot + j;
          edges[j] = GenreIdiom::lead_register::edges(
              scene.synthBBanks[slot / count].patterns[slot % count]);
        }
        const auto shift = bar & 1
            ? GenreIdiom::lead_register::fitBetween(scratch.synthB, 53, edges, bar)
            : GenreIdiom::lead_register::None;
        assert(shift == draft.bars[bar].leadVoicing);
        assert(!memcmp(&scratch.synthB, &z, sizeof z));
      }
      if(!(active&(1u<<bar)))assert(!memcmp(&d,&initial.drumBanks[b].patterns[i],sizeof d));
      if(!(active&(16u<<bar)))assert(!memcmp(&a,&initial.synthABanks[b].patterns[i],sizeof a));
      if(!(active&(256u<<bar)))assert(!memcmp(&z,&initial.synthBBanks[b].patterns[i],sizeof z));
      for(int lane=0;lane<3;lane++)if(!(active&(1u<<(4*lane+bar))))assert(start.rerollOrdinal[4*lane+bar]==draft.rerollOrdinal[4*lane+bar]);
      if(recipe==22){
        int k=kit(d);
        assert(k>=0 && k<6);
        if(!bar)printf("%d",k);
        kits[bar].insert(k);if(draw<6)first[bar].insert(k);
        miss+=((mask(d,0)&0x1111)!=0x1111)||(((mask(d,1)|mask(d,7))&0x1010)!=0x1010);
      }
      for(auto p:{&a,&z})for(int s=0;s<16;s++){
        auto& n=p->steps[s]; if(n.note<0)continue;
        const auto& chord=chords[bar].steps[s];
        bad+=!(chord.chordPcs&(1u<<(n.note%12)));
        if(n.slide && s>0 && p->steps[s-1].note==n.note)
          wrongties+=chords[bar].steps[s-1].chordPcs!=chord.chordPcs;
      }
    }
  }
  assert(!bad && !wrongties && !miss && !no);
  if(recipe==22)for(int bar=0;bar<4;bar++)assert(first[bar].size()==((active&(1u<<bar))?6u:1u));
  printf(" six=");for(auto& x:first)printf("%zu",x.size());
  printf(" total=");for(auto& x:kits)printf("%zu",x.size());
  printf(" bounds=%d wrong=%d ties=%d miss=%d no=%d\n",bounds,bad,wrongties,miss,no);fflush(stdout);
  if(placed){
    if(graph) {
      GroovePuterHarmony::SongHarmonicState finalState{};
      assert(loadGraphSongHarmonicStateAt(e,scene,rec.songSlot,rec.songStart,4,finalState));
      assert(finalState.harmony.eventCount==harmony.eventCount);
      for(int i=0;i<harmony.eventCount;++i){
        assert(finalState.harmony.events[i].state.pitchMask==harmony.events[i].state.pitchMask);
        assert(finalState.harmony.events[i].state.rootPc==harmony.events[i].state.rootPc);
      }
    }
    assert(cancelTakeReroll(e,draft,kGuard)==GroovePuterUndo::UndoResult::Restored);
  } else discardTakeDraft(e,draft,kGuard);
}
int main(){
for(bool placed:{true,false})for(int seed:{654321,1,42})for(int g:{0,1})for(int depth:{1,2})for(unsigned open:{0xfffu,0xfu,0xf00u,0xf0u}){
  audit(22,g,depth,seed,open,placed);
  if(open!=0xf)audit(0,g,depth,seed,open,placed);
}
for (int graph : {0, 1}) growAfterDraft(graph);
}
