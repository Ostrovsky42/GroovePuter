include ../tests/live_0966.mk
glide: $(filter-out ../build/obj/sdl_main.cpp.o,$(objects)) felucca_analog_c.o ../tests/test_0975_glide.cpp
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SDL_GFX_CFLAGS) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o ../build/glide
.PHONY: glide
