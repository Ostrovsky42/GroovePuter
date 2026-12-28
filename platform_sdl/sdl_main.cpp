#include "src/input/live_parameter.h"
#include <cmath>
#include <functional>
#include <stdio.h>
#include <string>

#include <SDL.h>
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

#include "sdl_display.h"
#include "../cardputer_display.h"
#include "../src/ui/miniacid_display.h"
#include "../src/ui/seqtrak_editor.h"
#include "../src/ui/seqtrak_drums.h"
#include "../src/ui/ui_common.h"
#include "../src/dsp/miniacid_engine.h"
#include "../src/audio/audio_config.h"
#include "scene_storage_sdl.h"
#include "../src/sampler/ram_sample_store.h"
#include "../src/input/performance_keyboard.h"
#include "../src/input/performance_harmony_bridge.h"
#include "../src/input/performance_harmony_route_cache.h"
#include "../src/input/internal_synth_output.h"
#include "../src/audio/audio_mutation_gate.h"
#include "../src/audio/pattern_paging.h"
#include "arduino_compat.h"

// Define Serial and SD instances for SDL build
SerialMock Serial;
SDMock SD;

#ifndef __EMSCRIPTEN__
#include "../src/audio/desktop_audio_recorder.h"
#else
#include "../src/audio/wasm_audio_recorder.h"
#endif

struct AudioContext {
  explicit AudioContext(float sampleRate)
      : storage(),
#if GROOVEPUTER_ENABLE_SAMPLER
        pool(),
#endif
        synth(sampleRate, &storage),
        internalSynthOutput(synth, mutationGate),
        device(0) {
#if GROOVEPUTER_ENABLE_SAMPLER
    synth.sampleStore = &pool;
#endif
  }
  SceneStorageSdl storage;
#if GROOVEPUTER_ENABLE_SAMPLER
  RamSampleStore pool;
#endif
  MiniAcid synth;
  AudioMutationGate mutationGate;
  InternalSynthOutput internalSynthOutput;
  SDL_AudioDeviceID device;
#ifndef __EMSCRIPTEN__
  DesktopAudioRecorder recorder;
#else
  WasmAudioRecorder recorder;
#endif
};

struct AppState {
  AppState() : audio(kSampleRate), keyboard(router) {}
  AudioContext audio;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard;
  GroovePuterPerformance::PerformanceHarmonyBridge harmonyBridge;
  GroovePuterPerformance::PerformanceHarmonyRouteCache harmonyRouteCache;
  IGfx* gfx = nullptr;
  SDLDisplay* sdl = nullptr;
  CardputerDisplay* card = nullptr;
  MiniAcidDisplay* ui = nullptr;
  bool running = true;
  bool cleaned_up = false;
  unsigned long lastUIUpdate = 0;
};

static void audioCallback(void *userdata, Uint8 *stream, int len) {
  AudioContext *ctx = static_cast<AudioContext *>(userdata);
  ctx->mutationGate.waitAtAudioBoundary();
  int16_t *out = reinterpret_cast<int16_t *>(stream);
  size_t frames = static_cast<size_t>(len) / sizeof(int16_t);

  // Fill the output buffer using the synth
  ctx->synth.generateAudioBuffer(out, frames);
  ctx->recorder.writeSamples(out, frames);
}

static bool s_hKeyHeld = false;

static void handleEvents(AppState& s) {
  SDL_Event e;
  auto scaleMouse = [&](int value) {
    if (!s.sdl) return value;
    int scale = s.sdl->windowScale();
    if (scale <= 0) return value;
    return value / scale;
  };
  while (SDL_PollEvent(&e)) {
    if (e.type == SDL_QUIT) {
      if (s.ui) s.ui->closeLiveControl();
      s.running = false;
    } else if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
      if (s.ui) s.ui->closeLiveControl();
      s_hKeyHeld = false;
    } else if (e.type == SDL_MOUSEMOTION) {
      UIEvent grooveputerEvent{};
      grooveputerEvent.event_type = e.motion.state != 0 ? GROOVEPUTER_MOUSE_DRAG : GROOVEPUTER_MOUSE_MOVE;
      grooveputerEvent.alt = (SDL_GetModState() & KMOD_ALT) != 0;
      grooveputerEvent.ctrl = (SDL_GetModState() & KMOD_CTRL) != 0;
      grooveputerEvent.shift = false;  // Shift is not a control modifier.
      grooveputerEvent.meta = (SDL_GetModState() & KMOD_GUI) != 0;
      grooveputerEvent.x = scaleMouse(e.motion.x);
      grooveputerEvent.y = scaleMouse(e.motion.y);
      grooveputerEvent.dx = scaleMouse(e.motion.xrel);
      grooveputerEvent.dy = scaleMouse(e.motion.yrel);
      if ((e.motion.state & SDL_BUTTON_LMASK) != 0) {
        grooveputerEvent.button = MOUSE_BUTTON_LEFT;
      } else if ((e.motion.state & SDL_BUTTON_RMASK) != 0) {
        grooveputerEvent.button = MOUSE_BUTTON_RIGHT;
      } else if ((e.motion.state & SDL_BUTTON_MMASK) != 0) {
        grooveputerEvent.button = MOUSE_BUTTON_MIDDLE;
      }
      if (s.ui) s.ui->handleEvent(grooveputerEvent);
    } else if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) {
      UIEvent grooveputerEvent{};
      grooveputerEvent.event_type = e.type == SDL_MOUSEBUTTONDOWN ? GROOVEPUTER_MOUSE_DOWN : GROOVEPUTER_MOUSE_UP;
      grooveputerEvent.alt = (SDL_GetModState() & KMOD_ALT) != 0;
      grooveputerEvent.ctrl = (SDL_GetModState() & KMOD_CTRL) != 0;
      grooveputerEvent.shift = false;  // Shift is not a control modifier.
      grooveputerEvent.meta = (SDL_GetModState() & KMOD_GUI) != 0;
      grooveputerEvent.x = scaleMouse(e.button.x);
      grooveputerEvent.y = scaleMouse(e.button.y);
      switch (e.button.button) {
        case SDL_BUTTON_LEFT:
          grooveputerEvent.button = MOUSE_BUTTON_LEFT;
          break;
        case SDL_BUTTON_MIDDLE:
          grooveputerEvent.button = MOUSE_BUTTON_MIDDLE;
          break;
        case SDL_BUTTON_RIGHT:
          grooveputerEvent.button = MOUSE_BUTTON_RIGHT;
          break;
        default:
          grooveputerEvent.button = MOUSE_BUTTON_NONE;
          break;
      }
      if (s.ui) s.ui->handleEvent(grooveputerEvent);
    } else if (e.type == SDL_MOUSEWHEEL) {
      UIEvent grooveputerEvent{};
      grooveputerEvent.event_type = GROOVEPUTER_MOUSE_SCROLL;
      grooveputerEvent.alt = (SDL_GetModState() & KMOD_ALT) != 0;
      grooveputerEvent.ctrl = (SDL_GetModState() & KMOD_CTRL) != 0;
      grooveputerEvent.shift = false;  // Shift is not a control modifier.
      grooveputerEvent.meta = (SDL_GetModState() & KMOD_GUI) != 0;
      SDL_GetMouseState(&grooveputerEvent.x, &grooveputerEvent.y);
      grooveputerEvent.x = scaleMouse(grooveputerEvent.x);
      grooveputerEvent.y = scaleMouse(grooveputerEvent.y);
      grooveputerEvent.wheel_dx = e.wheel.x;
      grooveputerEvent.wheel_dy = e.wheel.y;
      if (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
        grooveputerEvent.wheel_dx = -grooveputerEvent.wheel_dx;
        grooveputerEvent.wheel_dy = -grooveputerEvent.wheel_dy;
      }
      if (s.ui) s.ui->handleEvent(grooveputerEvent);
    } else if (e.type == SDL_KEYDOWN) {
      if (e.key.repeat && s.ui && (s.ui->liveControlVisible() ||
          (e.key.keysym.scancode == SDL_SCANCODE_U &&
           (e.key.keysym.mod & KMOD_ALT)))) continue;
      if (s.ui) s.ui->dismissSplash();
      SDL_Scancode sc = e.key.keysym.scancode;
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
      // As on Cardputer, allow held arrows, never repeated edit/accept keys.
      if (e.key.repeat && sc != SDL_SCANCODE_UP && sc != SDL_SCANCODE_DOWN &&
          sc != SDL_SCANCODE_LEFT && sc != SDL_SCANCODE_RIGHT &&
          (seqtrak::editor().open()
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
           || seqtrak::drumPatterns().open()
#endif
          )) continue;
#endif
      UIEvent grooveputerEvent{};
      grooveputerEvent.event_type = GROOVEPUTER_KEY_DOWN;
      grooveputerEvent.alt = (e.key.keysym.mod & KMOD_ALT) != 0;
      grooveputerEvent.ctrl = (e.key.keysym.mod & KMOD_CTRL) != 0;
      grooveputerEvent.shift = false;  // Shift is not a control modifier.
      grooveputerEvent.meta = (e.key.keysym.mod & KMOD_GUI) != 0;
      grooveputerEvent.repeat = (e.key.repeat != 0);
      switch(sc) {
        case SDL_SCANCODE_DOWN:
          grooveputerEvent.scancode = GROOVEPUTER_DOWN;
          break;
        case SDL_SCANCODE_UP:
          grooveputerEvent.scancode = GROOVEPUTER_UP;
          break;
        case SDL_SCANCODE_LEFT:
          grooveputerEvent.scancode = GROOVEPUTER_LEFT;
          break;
        case SDL_SCANCODE_RIGHT:
          grooveputerEvent.scancode = GROOVEPUTER_RIGHT;
          break;
        case SDL_SCANCODE_ESCAPE:
          grooveputerEvent.scancode = GROOVEPUTER_ESCAPE;
          break;
        case SDL_SCANCODE_TAB:
          grooveputerEvent.scancode = GROOVEPUTER_TAB;
          break;
        default:
          break;
      }
      SDL_Keycode keycode = e.key.keysym.sym;
      if (keycode == SDLK_RETURN || keycode == SDLK_KP_ENTER) {
        grooveputerEvent.key = '\n';
      } else if (keycode == SDLK_TAB) {
        grooveputerEvent.key = '\t';
      } else if (keycode == SDLK_BACKSPACE) {
        grooveputerEvent.key = '\b';
      } else if (keycode >= 32 && keycode < 127) {
        grooveputerEvent.key = static_cast<char>(keycode);
      }

      if (!grooveputerEvent.alt && !grooveputerEvent.ctrl && !grooveputerEvent.meta &&
          (keycode == SDLK_h || sc == SDL_SCANCODE_H)) {
        s_hKeyHeld = true;
      }

      // Ctrl+G is the Aa key of the Cardputer: same application event as the local screen.
      UIEvent dispatched = grooveputerEvent;
      if (grooveputerEvent.ctrl && !grooveputerEvent.alt && !grooveputerEvent.meta &&
          (keycode == SDLK_g || sc == SDL_SCANCODE_G)) {
        dispatched = UIEvent{};
        dispatched.event_type = GROOVEPUTER_APPLICATION_EVENT;
        dispatched.app_event_type = GROOVEPUTER_APP_EVENT_CYCLE_GRID;
      }
      bool handledByUI = s.ui ? s.ui->handleEvent(dispatched) : false;
      if (handledByUI) continue;

      if (sc == SDL_SCANCODE_ESCAPE) {
        if (UI::dismissHintOverlay()) {
          if (s.ui) s.ui->update();
        }
        // s.running = false;
      } else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER) {
        if (s.ui) s.ui->dismissSplash();
        if (s.ui) s.ui->update();
      } else if (sc == SDL_SCANCODE_SPACE) {
        SDL_LockAudioDevice(s.audio.device);
        if (s.audio.synth.isPlaying()) {
          s.audio.synth.stop();
        } else {
          s.audio.synth.start();
        }
        SDL_UnlockAudioDevice(s.audio.device);
      } else if (sc == SDL_SCANCODE_LEFTBRACKET) {
        if (s.ui) s.ui->previousPage((SDL_GetModState() & KMOD_GUI) != 0);
        if (s.ui) s.ui->update();
      } else if (sc == SDL_SCANCODE_RIGHTBRACKET) {
        if (s.ui) s.ui->nextPage((SDL_GetModState() & KMOD_GUI) != 0);
        if (s.ui) s.ui->update();
      } else if (sc == SDL_SCANCODE_1) {
        SDL_LockAudioDevice(s.audio.device);
        s.audio.synth.toggleMute303(0);
        bool muted = s.audio.synth.is303Muted(0);
        SDL_UnlockAudioDevice(s.audio.device);
      } else if (sc == SDL_SCANCODE_2) {
        SDL_LockAudioDevice(s.audio.device);
        s.audio.synth.toggleMute303(1);
        bool muted = s.audio.synth.is303Muted(1);
        SDL_UnlockAudioDevice(s.audio.device);
      } else if (sc == SDL_SCANCODE_3) {
        SDL_LockAudioDevice(s.audio.device);
        s.audio.synth.toggleMuteKick();
        bool muted = s.audio.synth.isKickMuted();
        SDL_UnlockAudioDevice(s.audio.device);
      } else if (sc == SDL_SCANCODE_4) {
        SDL_LockAudioDevice(s.audio.device);
        s.audio.synth.toggleMuteSnare();
        bool muted = s.audio.synth.isSnareMuted();
        SDL_UnlockAudioDevice(s.audio.device);
      } else if (sc == SDL_SCANCODE_5) {
        SDL_LockAudioDevice(s.audio.device);
        s.audio.synth.toggleMuteHat();
        bool muted = s.audio.synth.isHatMuted();
        SDL_UnlockAudioDevice(s.audio.device);
      } else if (sc == SDL_SCANCODE_6) {
        SDL_LockAudioDevice(s.audio.device);
        s.audio.synth.toggleMuteOpenHat();
        bool muted = s.audio.synth.isOpenHatMuted();
        SDL_UnlockAudioDevice(s.audio.device);
      } else if (sc == SDL_SCANCODE_7) {
        SDL_LockAudioDevice(s.audio.device);
        s.audio.synth.toggleMuteMidTom();
        bool muted = s.audio.synth.isMidTomMuted();
        SDL_UnlockAudioDevice(s.audio.device);
      } else if (sc == SDL_SCANCODE_8) {
        SDL_LockAudioDevice(s.audio.device);
        s.audio.synth.toggleMuteHighTom();
        bool muted = s.audio.synth.isHighTomMuted();
        SDL_UnlockAudioDevice(s.audio.device);
      } else if (sc == SDL_SCANCODE_9) {
        SDL_LockAudioDevice(s.audio.device);
        s.audio.synth.toggleMuteRim();
        bool muted = s.audio.synth.isRimMuted();
        SDL_UnlockAudioDevice(s.audio.device);
      } else if (sc == SDL_SCANCODE_0) {
        SDL_LockAudioDevice(s.audio.device);
        s.audio.synth.toggleMuteClap();
        bool muted = s.audio.synth.isClapMuted();
        SDL_UnlockAudioDevice(s.audio.device);
      } else if (sc == SDL_SCANCODE_K) {
        SDL_LockAudioDevice(s.audio.device);
        s.audio.synth.setBpm(s.audio.synth.bpm() - 5.0f);
        SDL_UnlockAudioDevice(s.audio.device);
      } else if (sc == SDL_SCANCODE_L) {
        SDL_LockAudioDevice(s.audio.device);
        s.audio.synth.setBpm(s.audio.synth.bpm() + 5.0f);
        SDL_UnlockAudioDevice(s.audio.device);
      }
    } else if (e.type == SDL_KEYUP) {
      const SDL_Keycode keycode = e.key.keysym.sym;
      if (keycode == SDLK_h || e.key.keysym.scancode == SDL_SCANCODE_H) {
        s_hKeyHeld = false;
      }
      if (s.ui && keycode >= SDLK_1 && keycode <= SDLK_7) {
        UIEvent released{};
        released.event_type = GROOVEPUTER_KEY_UP;
        released.key = static_cast<char>(keycode);
        s.ui->handleEvent(released);
      }
      const bool modified = (e.key.keysym.mod & (KMOD_ALT | KMOD_CTRL | KMOD_SHIFT | KMOD_GUI)) != 0;
      if (!modified && keycode >= 32 && keycode < 127) {
        s.keyboard.keyUp(static_cast<char>(keycode));
      }
    }
  }
  if (s.ui && s.ui->liveControlVisible()) {
    const auto* keys = SDL_GetKeyboardState(nullptr);
    uint16_t digits = 0;
    uint8_t punches = 0;
    if (SDL_GetKeyboardFocus() && !(SDL_GetModState() &
        (KMOD_ALT | KMOD_CTRL | KMOD_GUI | KMOD_SHIFT))) {
      for (uint8_t i = 0; i < 10; ++i) {
        if (keys[SDL_SCANCODE_1 + i]) digits |= static_cast<uint16_t>(1u << i);
      }
      constexpr SDL_Scancode kPunchKeys[] = {
          SDL_SCANCODE_Q, SDL_SCANCODE_W, SDL_SCANCODE_E, SDL_SCANCODE_R
      };
      for (uint8_t i = 0; i < 4; ++i) {
        if (keys[kPunchKeys[i]]) punches |= static_cast<uint8_t>(1u << i);
      }
    }
    s.ui->reconcileLiveControlKeys(digits, punches, false);
  }
}

static void updateUI(AppState& s) {
  if (UI::updateHintOverlay(s_hKeyHeld, SDL_GetTicks())) {
    if (s.ui) s.ui->update();
  }
  unsigned long now = SDL_GetTicks();
  if (now - s.lastUIUpdate > 80) {
    s.lastUIUpdate = now;
    if (s.ui) s.ui->update();
  }
}

static void cleanup(AppState& s) {
  if (s.cleaned_up) return;
  
  // Auto-save scene before exit to prevent data loss
  SDL_LockAudioDevice(s.audio.device);
  s.audio.synth.stop(); // This also calls saveSceneToStorage()
  SDL_UnlockAudioDevice(s.audio.device);
  
  if (s.audio.recorder.isRecording()) {
    SDL_LockAudioDevice(s.audio.device);
    s.audio.recorder.stop();
    SDL_UnlockAudioDevice(s.audio.device);
    printf("WAV Recording stopped: %s\n", s.audio.recorder.filename().c_str());
  }
  SDL_CloseAudioDevice(s.audio.device);
  s.audio.mutationGate.setAudioTaskActive(false);
  delete s.ui;
  s.ui = nullptr;
  delete s.sdl;
  s.sdl = nullptr;
  delete s.card;
  s.card = nullptr;
  s.gfx = nullptr;
  SDL_Quit();
  s.cleaned_up = true;
}

static void mainLoopTick(void* userdata) {
  AppState* s = static_cast<AppState*>(userdata);
  handleEvents(*s);
  s->audio.internalSynthOutput.syncPatternOwnership();
  s->keyboard.setTransportPlaying(s->audio.synth.isPlaying());
  GroovePuterHarmony::HarmonySnapshot snapshot{};
  snapshot.status = GroovePuterHarmony::HarmonyStatus::NoHarmony;
  GroovePuterPerformance::HarmonyPlaybackPosition position{};
  const auto* origin = s->audio.synth.generatedSynthAOrigin();
  const auto* recipe = s->audio.synth.generatedPhraseRecipe();
  HarmonyCapture songCapture = HarmonyCapture::Invalid;
  bool keepHarmony = false;  // seqlock miss: keep the previous harmony context
  if (origin && recipe) {
    songCapture = s->audio.synth.tryCaptureHarmonyPlaybackPosition(position);
    keepHarmony = songCapture == HarmonyCapture::Unavailable;
  }
  if (songCapture == HarmonyCapture::Valid) {
    if (origin->common.harmonicAuthority ==
        GroovePuterHarmony::HarmonicAuthority::Graph) {
      using GroovePuterHarmony::SongHarmonicParticipant;
      SongHarmonicParticipant participants[
          GroovePuterHarmony::kMaxSongHarmonyParticipants]{};
      uint8_t participantCount = 0;
      if (recipe->songSlot >= 0 && recipe->songSlot < 2 &&
          recipe->songStart >= 0 && recipe->songStart < 128 &&
          recipe->bars > 0 && recipe->bars <= 8 &&
          s->audio.synth.tryCaptureSongHarmonicParticipants(
              static_cast<uint8_t>(recipe->songSlot),
              static_cast<uint8_t>(recipe->songStart), recipe->bars,
              participants, GroovePuterHarmony::kMaxSongHarmonyParticipants,
              participantCount)) {
        auto& cache = s->harmonyRouteCache;
        const std::string& project = PatternPagingService::currentProjectName();
        const uint32_t now = SDL_GetTicks();
        if (cache.shouldLookup(project, static_cast<uint8_t>(recipe->songSlot),
                               static_cast<uint8_t>(recipe->songStart),
                               participants, participantCount, now)) {
          GroovePuterHarmony::SongHarmonicState loaded{};
          const auto result = PatternPagingService::loadSongHarmonicState(
              static_cast<uint8_t>(recipe->songSlot),
              static_cast<uint8_t>(recipe->songStart), participants,
              participantCount, loaded);
          const bool ok = result == SongHarmonicStorageStatus::Ok;
          const bool retryable = result == SongHarmonicStorageStatus::NotFound ||
                                 result == SongHarmonicStorageStatus::IoError;
          cache.rememberResult(project, static_cast<uint8_t>(recipe->songSlot),
                               static_cast<uint8_t>(recipe->songStart),
                               participants, participantCount, now, ok,
                               retryable, ok ? &loaded : nullptr);
        }
        if (const auto* state = cache.stateFor(
                project, static_cast<uint8_t>(recipe->songSlot),
                static_cast<uint8_t>(recipe->songStart), participants,
                participantCount)) {
          (void)GroovePuterPerformance::makeGraphHarmonySnapshot(
              *state, participants, participantCount, *origin, *recipe,
              position, snapshot);
        }
      }
    } else {
      (void)GroovePuterPerformance::makeLegacyHarmonySnapshot(
          *origin, *recipe, position, snapshot);
    }
  } else if (!keepHarmony && !s->audio.synth.songModeEnabled()) {
    const auto* patternOrigin = s->audio.synth.generatedPatternHarmonyOrigin();
    GroovePuterPerformance::PatternHarmonyPlaybackPosition patternPosition{};
    if (patternOrigin) {
      const HarmonyCapture patternCapture =
          s->audio.synth.tryCapturePatternHarmonyPlaybackPosition(patternPosition);
      keepHarmony = patternCapture == HarmonyCapture::Unavailable;
      if (patternCapture == HarmonyCapture::Valid)
        (void)GroovePuterPerformance::makePatternHarmonySnapshot(
            *patternOrigin, patternPosition, snapshot);
    }
  }
  if (!keepHarmony) s->harmonyBridge.update(s->keyboard, snapshot);
  s->keyboard.service(SDL_GetTicks() * 1000u);
  if(s->audio.synth.pendingSwingProjection.load() || FxBank::ramp.left || KnobMotion::recorder().take.count || KnobMotion::capturing || KnobMotion::recorder().dirty){
    SDL_LockAudioDevice(s->audio.device);
    GroovePuterMidi::ProjectTransportBlockSnapshot pos{};
    pos.valid=true;pos.playing=s->audio.synth.isPlaying();
    const auto t=s->audio.synth.transportElapsedTicks();
    pos.barCounter=t/384;pos.phaseQ16=uint16_t((t%384)*65536u/384);
    LiveLearn::serviceMotion(s->audio.synth,pos);
    SDL_UnlockAudioDevice(s->audio.device);
  }
  updateUI(*s);
  if (!s->running) {
#ifdef __EMSCRIPTEN__
    emscripten_cancel_main_loop();
#endif
    cleanup(*s);
  }
}

int main(int argc, char **argv) {
  (void)argc;
  (void)argv;

  if (SDL_Init(SDL_INIT_AUDIO | SDL_INIT_EVENTS | SDL_INIT_VIDEO) != 0) {
    fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
    return 1;
  }

  AppState state;

  int winw = 240;
  int winh = 135;

  if (argc > 1 && std::string(argv[1]) == "card") {
    state.card = new CardputerDisplay();
    state.gfx = state.card;
  } else {
    state.sdl = new SDLDisplay(winw, winh, "MiniAcid");
    state.gfx = state.sdl;
  }

  if (!state.gfx) {
    fprintf(stderr, "Failed to create gfx backend\n");
    SDL_Quit();
    return 1;
  }

  state.gfx->begin();
  state.audio.synth.init();
  
#if GROOVEPUTER_ENABLE_SAMPLER
  // Initialize sample index and register files into the store
  state.audio.synth.sampleIndex.scanDirectory("../samples");
  for (const auto& file : state.audio.synth.sampleIndex.getFiles()) {
      state.audio.pool.registerFile(file.id, file.fullPath);
  }

#endif
  SDL_AudioSpec desired{};
  desired.freq = kSampleRate;
  desired.format = AUDIO_S16SYS;
  desired.channels = 1;
  desired.samples = kBlockFrames;
  desired.callback = audioCallback;
  desired.userdata = &state.audio;

  SDL_AudioSpec obtained{};
  state.audio.device = SDL_OpenAudioDevice(nullptr, 0, &desired, &obtained, 0);
  if (state.audio.device == 0) {
    fprintf(stderr, "Failed to open audio: %s\n", SDL_GetError());
    SDL_Quit();
    return 1;
  }

  SDL_PauseAudioDevice(state.audio.device, 0); // start playback
  state.audio.mutationGate.setAudioTaskActive(true);
  if (!state.router.addSink(state.audio.internalSynthOutput)) {
    fprintf(stderr, "Failed to connect internal synth MIDI sink\n");
  }

  state.ui = new MiniAcidDisplay(*state.gfx, state.audio.synth, state.keyboard);
  AudioGuard guard;
  guard.lock = [](void* ctx) { SDL_LockAudioDevice((SDL_AudioDeviceID)(uintptr_t)ctx); };
  guard.unlock = [](void* ctx) { SDL_UnlockAudioDevice((SDL_AudioDeviceID)(uintptr_t)ctx); };
  guard.context = (void*)(uintptr_t)state.audio.device;
  state.ui->setAudioGuard(guard);
  state.ui->setAudioRecorder(&state.audio.recorder);

#ifdef __EMSCRIPTEN__
  emscripten_set_main_loop_arg(mainLoopTick, &state, 0, 1);
#else
  while (state.running) {
    mainLoopTick(&state);
    if (!state.running) break;
    SDL_Delay(10);
  }
  cleanup(state);
#endif

  return 0;
}
