include Makefile
objects := $(foreach s,$(SOURCES),../build/obj/$(notdir $(s)).o)
$(objects): | ../build/obj
../build/obj:
	mkdir -p $@
define one
../build/obj/$(notdir $(1)).o: $(1)
	$$(CXX) $$(CXXFLAGS) $$(SDL_CFLAGS) $$(SDL_GFX_CFLAGS) -MMD -MP -c $$< -o $$@
endef
$(foreach s,$(SOURCES),$(eval $(call one,$(s))))
-include $(objects:.o=.d)
quick: $(objects) felucca_analog_c.o
	$(CXX) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o ../build/grooveputer-sdl
live: $(filter-out ../build/obj/sdl_main.cpp.o,$(objects)) felucca_analog_c.o ../tests/test_0966_live.cpp
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SDL_GFX_CFLAGS) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o ../build/live
.PHONY: quick live learn-ui
learn-ui: $(filter-out ../build/obj/sdl_main.cpp.o,$(objects)) felucca_analog_c.o ../tests/test_0975_learn_ui.cpp
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SDL_GFX_CFLAGS) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o ../build/uitest
.PHONY: radio
radio: $(filter-out ../build/obj/sdl_main.cpp.o,$(objects)) felucca_analog_c.o ../tests/test_0975_radio_session.cpp
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SDL_GFX_CFLAGS) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o ../build/radio
.PHONY: reload-scene
reload-scene: $(filter-out ../build/obj/sdl_main.cpp.o,$(objects)) felucca_analog_c.o ../tests/test_0975_scene_reload.cpp
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SDL_GFX_CFLAGS) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o ../build/reload-scene
