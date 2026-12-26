// Run from a scratch directory. The script copies the tracked legacy fixture
// and starts a fresh process for the subsequent Save As / reload comparison.
#include "src/input/live_parameter.h"
#include "platform_sdl/scene_storage_sdl.h"
#include <cassert>
#include <cstdio>

SerialMock Serial;
SDMock SD;

int main(int argc,char** argv) {
    assert(argc==3);
    SceneStorageSdl storage;
    MiniAcid engine(44100.f,&storage);
    engine.init();
    assert(engine.loadSceneByName(argv[1]));
    assert(!engine.isPlaying());
    const auto& scene=engine.sceneManager().currentScene();
    assert(scene.knobMotion.empty() && scene.soundBank.empty());
    assert(LiveLearn::state().masterLocked());
    assert(engine.saveSceneAs(argv[2]));
    std::printf("Legacy scene %s to %s: PASS\n",argv[1],argv[2]);
}
