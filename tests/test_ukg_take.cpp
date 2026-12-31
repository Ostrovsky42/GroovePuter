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
#include "src/generation/idiom/genre_idiom.h"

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
    scene.activeSongSlot = 0;
    scene.songs[0] = Song{};
    scene.songs[1] = Song{};
    scene.feel.patternBars = 1;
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
void audit(int recipe, int graph, int depth, int seed, unsigned open, bool placed) {
  Fixture f;
  auto& e=f.engine;
  auto& scene=e.sceneManager().currentScene();
  scene.genre={};
  e.genreManager().setGenerativeMode(GenerativeMode::UkGarage);
  e.genreManager().setRecipe(recipe);
  e.modeManager().setGenerationSeed(seed);
  scene.genre.generativeMode=13;
  scene.genre.recipe=recipe;
  scene.genre.harmonicAuto=false;
  scene.genre.harmonicStrategy=graph;
  scene.genre.rhythmSelectionMode=static_cast<uint8_t>(RhythmSelectionMode::Auto);
  scene.generatorParams.scaleRoot=0;
  scene.generatorParams.scale=static_cast<ScaleType>(kScaleMinor);
  GroovePuterState::setGenerationLevel(static_cast<RealizationLevel>(depth));
  GroovePuterState::setGenerationLiveliness(GroovePuterState::GenerationLiveliness::Normal);
  GroovePuterMaterial::TakeRerollSession draft{};
  if(placed){
    auto result=GeneratedPhraseSong::generate(e,4,0,kGuard);
    assert(result.status==LifecycleStatus::CommittedNow);
    assert(beginTakeReroll(e,draft)==S::Applied);
  } else assert(beginTakeDraft(e,draft,scene.genre,kGuard)==S::Applied);
  const auto& rec=draft.recipe;
  assert(rec.genre.generativeMode==13 && rec.genre.recipe==recipe && rec.genre.harmonicStrategy==graph);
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
  int bad=0,miss=0,no=0;
  if(open==0xf00)draft.onBars=0x7;
  unsigned active=open&draft.enabledCells();
  printf("placed%d r%d g%d p%d seed%d open%x ",placed,recipe,graph,depth+1,seed,open);
  for(int draw=0;draw<25;draw++){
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
      if(!(active&(1u<<bar)))assert(!memcmp(&d,&initial.drumBanks[b].patterns[i],sizeof d));
      if(!(active&(16u<<bar)))assert(!memcmp(&a,&initial.synthABanks[b].patterns[i],sizeof a));
      if(!(active&(256u<<bar)))assert(!memcmp(&z,&initial.synthBBanks[b].patterns[i],sizeof z));
      for(int lane=0;lane<3;lane++)if(!(active&(1u<<(4*lane+bar))))assert(start.rerollOrdinal[4*lane+bar]==draft.rerollOrdinal[4*lane+bar]);
      const unsigned low=GenreIdiom::genre_lab::cells::onsetMask(a);
      const unsigned high=GenreIdiom::genre_lab::cells::onsetMask(z);
      if(recipe==38) {
        if(active&(16u<<bar)) miss+= (low & 0x1010) || ((mask(d,0) & ~0x1010u & low)!=(mask(d,0)&~0x1010u));
        if(active&(256u<<bar)) bad+=!!(low&high);
      }
    }
  }
  printf("bad=%d miss=%d no=%d\n",bad,miss,no);fflush(stdout);
  assert(!bad && !miss && !no);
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
for(bool placed:{true,false})for(int seed:{654321,1,42})for(int g:{0,1})for(int depth:{1,2})for(unsigned open:{0xfffu,0xf00u,0xf0u,0xff0u})
  for(int recipe:{0,36,38})audit(recipe,g,depth,seed,open,placed);
}
