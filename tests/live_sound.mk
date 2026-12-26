include ../tests/live_0966.mk
.PHONY: test-sound
test-sound: $(filter-out ../build/obj/sdl_main.cpp.o,$(objects)) felucca_analog_c.o ../tests/test_0975_sound.cpp
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SDL_GFX_CFLAGS) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o ../build/test-sound
