# make -C platform_sdl -f ../tests/seqtrak_sdl.mk -j3 check
include Makefile
OUT ?= ../build/seqtrak-sdl
COMMON := $(filter-out sdl_main.cpp,$(SOURCES))
obj = $(OUT)/$(notdir $(1)).o
OBJECTS := $(foreach file,$(COMMON),$(call obj,$(file)))
SEQTRAK_FLAGS ?= -DSEQTRAK_EDIT_SIMULATOR
FLAGS := $(CXXFLAGS) $(SDL_CFLAGS) $(SDL_GFX_CFLAGS) $(SEQTRAK_FLAGS) -Wno-c++20-extensions
define compile
$(call obj,$(1)): $(1)
	@mkdir -p $(OUT)
	$$(CXX) $$(FLAGS) -MMD -MP -c $$< -o $$@
endef
$(foreach file,$(SOURCES) ../tests/test_seqtrak_ui.cpp ../tests/test_seqtrak_import.cpp ../tests/test_seqtrak_device_ui.cpp ../tests/test_editor_navigation.cpp,$(eval $(call compile,$(file))))
$(OUT)/%: $(OUT)/%.cpp.o $(OBJECTS) felucca_analog_c.o
	$(CXX) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o $@
.PHONY: check simulator objects
objects: $(OBJECTS)
simulator: $(OUT)/sdl_main
check: $(OUT)/test_seqtrak_ui $(OUT)/test_seqtrak_import
	SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy $(OUT)/test_seqtrak_ui
	$(OUT)/test_seqtrak_import
-include $(wildcard $(OUT)/*.d)
