# Grand Horse Mountain — Native C11 + Metal (Apple Silicon)

CC      := clang
ARCH    := -arch arm64
CFLAGS  := $(ARCH) -std=c11 -O3 -Wall -Wextra -Isrc -Isrc/procgen
OBJCFL  := $(ARCH) -O3 -Wall -Wextra -fobjc-arc -Isrc -Isrc/procgen
LDFLAGS := $(ARCH) -framework Cocoa -framework Metal -framework MetalKit -framework QuartzCore -framework AudioToolbox -framework GameController -lm

C_SRCS  := src/hm_slice.c src/hm_cdlod.c src/hm_world.c src/hm_anim.c src/hm_spectacle.c src/hm_models.c src/hm_ghost.c src/hm_combat.c src/hm_dungeon.c src/hm_village.c src/hm_peers.c src/hm_game.c src/hm_audio.c \
           src/procgen/hm_proc_mesh.c src/procgen/hm_proc_trees.c src/procgen/hm_proc_buildings.c src/procgen/hm_proc_dungeon.c src/procgen/hm_proc_props.c src/procgen/hm_proc_models.c
HEADERS := $(wildcard src/*.h) $(wildcard src/procgen/*.h)
C_OBJS  := $(patsubst src/%.c,build/%.o,$(C_SRCS))
M_OBJ   := build/hm_macos.o
TARGET  := horsemountain

.PHONY: all clean test run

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

clean:
	rm -rf build $(TARGET)
