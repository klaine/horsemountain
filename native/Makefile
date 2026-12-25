# Grand Horse Mountain — Native C11 + Metal (Apple Silicon), and Direct3D 11 (Windows x86-64, `make windows`)

CC      := clang
ARCH    := -arch arm64
CFLAGS  := $(ARCH) -std=c11 -O3 -Wall -Wextra -Isrc -Isrc/procgen
OBJCFL  := $(ARCH) -O3 -Wall -Wextra -fobjc-arc -Isrc -Isrc/procgen
LDFLAGS := $(ARCH) -framework Cocoa -framework Metal -framework MetalKit -framework QuartzCore -framework AudioToolbox -framework GameController -lm

C_SRCS  := src/hm_files.c src/hm_slice.c src/hm_cdlod.c src/hm_world.c src/hm_anim.c src/hm_spectacle.c src/hm_models.c src/hm_ghost.c src/hm_blaze.c src/hm_give.c src/hm_combat.c src/hm_dungeon.c src/hm_village.c src/hm_peers.c src/hm_game.c src/hm_audio.c \
           src/procgen/hm_proc_mesh.c src/procgen/hm_proc_trees.c src/procgen/hm_proc_buildings.c src/procgen/hm_proc_dungeon.c src/procgen/hm_proc_props.c src/procgen/hm_proc_models.c src/procgen/hm_proc_fine.c
HEADERS := $(wildcard src/*.h) $(wildcard src/procgen/*.h)
C_OBJS  := $(patsubst src/%.c,build/%.o,$(C_SRCS))
M_OBJ   := build/hm_macos.o
TARGET  := horsemountain

# Windows x86-64 (Direct3D 11 + WASAPI + Win32), cross-compiled by Zig from any host; on Windows, `build-windows.ps1`.
WIN_EXE  := horsemountain.exe
WIN_CC   := zig cc -target x86_64-windows-gnu
WIN_SRCS := $(C_SRCS) src/hm_scene.c platform/windows/hm_windows.c platform/windows/hm_win_render.c platform/windows/hm_win_ui.c platform/windows/hm_win_baked.c
WIN_LIBS := -ld3d11 -ldxgi -lole32 -luuid -lgdi32 -luser32 -lws2_32

.PHONY: all clean test run windows

all: $(TARGET)

build:
	@mkdir -p build build/procgen

build/%.o: src/%.c $(HEADERS) | build
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(M_OBJ): platform/macos/hm_macos.m $(HEADERS) | build
	$(CC) $(OBJCFL) -c $< -o $@

$(TARGET): $(C_OBJS) $(M_OBJ)
	$(CC) $^ $(LDFLAGS) -o $@

test: $(TARGET)
	./$(TARGET) --self-test ../slopes/g2.json

run: $(TARGET)
	./$(TARGET) ../slopes/g2.json

windows: $(WIN_EXE)

# (What is built into it: its land, its figure and its shaders, deflated, by Node.)
BAKED := build/baked/baked.bin
$(BAKED): tools/pack.mjs ../slopes/g2.json ../slopes/g2-threewaters.json ../figures/superhero-male.glb $(wildcard shaders/hlsl/*.hlsl*) | build
	node tools/pack.mjs

$(WIN_EXE): $(WIN_SRCS) $(HEADERS) $(wildcard platform/windows/*.h) $(BAKED)
	$(WIN_CC) -std=c11 -O2 -Wall -Wextra -Isrc -Isrc/procgen -Iplatform/windows $(WIN_SRCS) $(WIN_LIBS) -o $@

clean:
	rm -rf build $(TARGET) $(WIN_EXE)
