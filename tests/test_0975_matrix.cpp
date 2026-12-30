#include <cassert>
#include <filesystem>
#include <string>
#define private public
#include "src/dsp/miniacid_engine.h"
#undef private
#include "src/audio/song_page_transition.h"
#include "src/ui/pages/song_page.h"
#include "sdl_display.h"
#include "src/ui/ui_common.h"
#include "scene_storage_sdl.h"
SerialMock Serial;
SDMock SD;

struct MatrixScreen : SDLDisplay {
  MatrixScreen() : SDLDisplay(240,135,"LIVE") {}
  std::string labels;
  void drawText(int x,int y,const char* t) override {
    if (y>=16 && y<109) {
      assert(x>=0 && x+textWidth(t)<=240 && y+fontHeight()<=109);
      labels+=t;
      labels+=' ';
    }
    SDLDisplay::drawText(x,y,t);
  }
  void capture() {
    auto* r=SDL_GetRenderer(SDL_GetWindowFromID(1));
    assert(r && SDL_GetRenderTarget(r));
    auto* s=SDL_CreateRGBSurfaceWithFormat(0,240,135,32,SDL_PIXELFORMAT_ARGB8888);
    assert(s);
    assert(!SDL_RenderReadPixels(r,nullptr,s->format->format,s->pixels,s->pitch));
    assert(!SDL_SaveBMP(s,"matrix.bmp"));
    SDL_FreeSurface(s);
  }
};

int main() {
  using namespace SongLive;
  MatrixScreen screen;
  screen.begin();
  char temp[]="/tmp/matrix-XXXXXX";
  assert(mkdtemp(temp));
  SD.setRoot(temp);
  SceneStorageSdl storage;
  MiniAcid e(44100.f,&storage);
  e.init();
  e.setSongLength(10);
  for(int i=0;i<10;++i) {
    e.setSongPattern(i,SongTrack::SynthA,i);
    e.setSongPattern(i,SongTrack::SynthB,i%3 ? i/2 : -1);
    e.setSongPattern(i,SongTrack::Drums,i%4);
    e.setSongPattern(i,SongTrack::Voice,-1);
  }
  e.setSongMode(true);
  e.setSongPosition(0);
  e.setLoopRange(0,9);
  e.setLoopMode(false);
  auto& scene=e.sceneManager().currentScene();
  scene.songs[e.songPlaybackSlot()].positions[0].dx = 16;
  scene.feel.patternBars=1;
  auto tick=[&](int n) { while(n-->0) {++e.currentTick_; e.advanceTick();} };
  SongPage page(screen,e,{});
  auto send=[&](char key,KeyScanCode scan=KeyScanCode{}) {
    UIEvent event{};
    event.key=key; event.scancode=scan; event.event_type=GROOVEPUTER_KEY_DOWN;
    assert(page.handleEvent(event));
  };
  send('z'); send(0,GROOVEPUTER_RIGHT); send('\n');
  assert(!e.isPlaying() && e.currentSongPosition()==1);
  e.start(); tick(1);
  send(0,GROOVEPUTER_RIGHT); send('\n');
  assert(e.liveQueuedRow()==2);
  send(0,GROOVEPUTER_RIGHT); send('\n');
  assert(e.liveQueuedRow()==3);
  UI::UiShellFrameModel model{};
  UI::beginShellFrameModel(model); page.draw(screen); UI::endShellFrameModel();
  LayoutManager::drawHeader(screen,"LIVE",120,"SONG",false);
  LayoutManager::drawFooter(screen,model.footer.left,model.footer.right);
  assert(screen.labels.find("A B DX DRUMS VOICE ")!=std::string::npos);
  assert(screen.labels.find("01 01 - 16 01 - ")!=std::string::npos);
  assert(screen.labels.find("BAR")!=std::string::npos);
  screen.capture();
  tick(383); assert(e.currentSongPosition()==1);
  tick(1); assert(e.currentSongPosition()==3 && e.liveQueuedRow()<0);
  assert(e.transportElapsedTicks()==384);
  send('\n'); send(27); assert(e.liveQueuedRow()<0);
  send(27); assert(!e.loopModeEnabled() && e.currentSongPosition()==3);
  tick(1);
  assert(e.requestLiveLaunch(2,1,3,LaunchWhen::Now)==Result::Queued);
  tick(22); assert(e.currentSongPosition()==3);
  tick(1); assert(e.currentSongPosition()==2 && e.currentStepIndex==0);
  assert(e.requestLiveLaunch(1,1,3,LaunchWhen::Beat)==Result::Queued);
  tick(71); assert(e.currentSongPosition()==2);
  tick(1); assert(e.currentSongPosition()==1 && e.currentStepIndex==0);
  e.setSongReverse(true);
  tick(384); assert(e.currentSongPosition()==3);
  e.setSongReverse(false);
  tick(384); assert(e.currentSongPosition()==1);
  scene.feel.patternBars=2;
  assert(e.requestLiveLaunch(4,4,1,LaunchWhen::Phrase)==Result::Queued);
  tick(767); assert(e.currentSongPosition()==1);
  tick(1); assert(e.currentSongPosition()==4);
  tick(768); assert(e.currentSongPosition()==4);
  assert(e.requestLiveLaunch(2,0,8,LaunchWhen::Now)==Result::Queued);
  scene.feel.swingPct++;
  tick(24); assert(e.currentSongPosition()==4 && e.liveQueuedRow()<0);
  assert(e.liveLaunchResult()==Result::NotReady);
  assert(e.requestLiveLaunch(2,0,8,LaunchWhen::Now)==Result::Queued);
  e.cancelLiveLaunch(); tick(24); assert(e.currentSongPosition()==4);
  assert(e.requestLiveLaunch(2,0,8,LaunchWhen::Now)==Result::Queued);
  e.pauseTransport(); assert(e.liveQueuedRow()<0);
  e.continueTransport(); tick(24); assert(e.currentSongPosition()==4);
  e.stop();
  e.endLiveWindow();
  e.setSongPosition(0);
  scene.feel.patternBars=1;
  e.start(); tick(1);
  namespace Q=GroovePuterRhythm::QuantizedGenerationDetail;
  const auto lease=Q::acquireWriteLease();
  assert(lease.slot>=0);
  Q::publishWriteSlot(lease.slot);
  assert(e.requestLiveLaunch(3,0,8,LaunchWhen::Bar)==Result::Busy);
  assert(Q::g_publishedSlot.load()==lease.slot);
  Q::clearPublished(GroovePuterRhythm::QuantizedGenerationStatus::CancelledExplicit);
  using Pages=PatternPagingService;
  assert(Pages::setProjectName("matrix"));
  assert(Pages::savePage(1,scene));
  assert(Pages::savePage(0,scene));
  for (int row : {6,7}) {
    for (int i=0;i<3;++i) e.setSongPattern(row,SongTrack(i),16+row-6);
  }
  auto prepare=[&]{
    SongPageTransition::Lease guard;
    assert(guard);
    return SongPageTransition::prepare(e,AudioGuard{});
  };
  // Replace row 2 with row 4, but let its page miss the BAR deadline.
  // Row 2 is also the natural successor, so a fall-through would play it.
  for (int i=0;i<3;++i) e.setSongPattern(3,SongTrack(i),16);
  send('z'); send(0,GROOVEPUTER_RIGHT); send('\n');
  assert(e.liveQueuedRow()==1);
  send(0,GROOVEPUTER_RIGHT); send(0,GROOVEPUTER_RIGHT); send('\n');
  assert(e.liveQueuedRow()==3 && e.nextSongRequiredPage()==1);
  tick(383);
  assert(e.currentSongPosition()==0 && e.liveQueuedRow()==3);
  tick(1);
  assert(e.liveLaunchResult()==Result::NotReady && e.liveQueuedRow()<0);
  assert(e.currentSongPosition()==0 && e.currentPageIndex()==0);
  assert(e.current303PatternIndex()==0 && e.currentDrumPatternIndex()==0);
  screen.labels.clear();
  UI::beginShellFrameModel(model); page.draw(screen); UI::endShellFrameModel();
  assert(screen.labels.find("PLAY 001")!=std::string::npos);
  assert(screen.labels.find("NOT READY")!=std::string::npos);
  tick(384);
  assert(e.currentSongPosition()==1 && e.transportElapsedTicks()==768);

  // A failed launch halfway through a two-bar row must not restart it.
  scene.feel.patternBars=2;
  send('\n'); tick(384);
  assert(e.liveLaunchResult()==Result::NotReady && e.currentSongPosition()==1);
  assert(e.cycleBarIndex()==1 && e.liveQueuedRow()<0);
  // Esc cancels the replacement and restores the ordinary row progression.
  send(0,GROOVEPUTER_LEFT); send(0,GROOVEPUTER_LEFT); send('\n');
  assert(e.liveQueuedRow()==1);
  send(0,GROOVEPUTER_RIGHT); send(0,GROOVEPUTER_RIGHT); send('\n');
  assert(e.liveQueuedRow()==3);
  send(27);
  assert(e.liveLaunchResult()==Result::Cancelled && e.liveQueuedRow()<0);
  tick(384);
  assert(e.currentSongPosition()==2 && e.cycleBarIndex()==0);
  scene.feel.patternBars=1;
  send(27);
  assert(e.requestLiveLaunch(6,0,8,LaunchWhen::Now)==Result::Queued);
  assert(prepare()==SongPageTransition::Result::Ready);
  assert(e.requestLiveLaunch(7,0,8,LaunchWhen::Now)==Result::Queued);
  tick(24);
  assert(e.liveLaunchResult()==Result::NotReady && e.currentPageIndex()==0);
  assert(e.requestLiveLaunch(7,0,8,LaunchWhen::Now)==Result::Queued);
  assert(prepare()==SongPageTransition::Result::Ready);
  tick(24);
  assert(e.currentSongPosition()==7 && e.currentPageIndex()==1);
  assert(e.requestLiveLaunch(6,0,8,LaunchWhen::Bar)==Result::Queued);
  e.stop(); assert(e.liveQueuedRow()<0);
  for(int i=0;i<3;++i) for(int j=0;j<3;++j) scene.songs[1].positions[i].patterns[j]=16+i;
  e.setActiveSongSlot(1);
  e.setSongLength(3);
  e.setSongPosition(0);
  e.start(); tick(1);
  assert(e.requestLiveLaunch(2,1,2,LaunchWhen::Now)==Result::Queued);
  tick(24);
  assert(e.currentSongPosition()==2 && e.songPlaybackSlot()==1);
  e.stop();
  scene.liveView={1,2,LaunchWhen::Beat};
  const auto saved=e.sceneManager().dumpCurrentScene();
  scene.liveView={};
  assert(e.sceneManager().loadScene(saved));
  const auto prefs=e.sceneManager().currentScene().liveView;
  assert(prefs.first==1 && prefs.count==2 && prefs.when==LaunchWhen::Beat);
  assert(e.sceneManager().loadSceneJson(saved));
  assert(e.sceneManager().currentScene().liveView.encode()==prefs.encode());
  std::filesystem::remove_all(temp);
  puts("LIVE matrix SDL: PASS");
}
