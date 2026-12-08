# Grand Horse Mountain — Native C11 + Metal (Apple Silicon)

CC      := clang
ARCH    := -arch arm64
CFLAGS  := $(ARCH) -std=c11 -O3 -Wall -Wextra -Isrc
OBJCFL  := $(ARCH) -O3 -Wall -Wextra -fobjc-arc -Isrc
LDFLAGS := $(ARCH) -framework Cocoa -framework Metal -framework MetalKit -framework QuartzCore -framework AudioToolbox -framework GameController -lm

C_SRCS  := src/hm_slice.c src/hm_cdlod.c src/hm_world.c src/hm_anim.c src/hm_spectacle.c src/hm_models.c src/hm_ghost.c src/hm_combat.c src/hm_dungeon.c src/hm_village.c src/hm_peers.c src/hm_game.c src/hm_audio.c
C_OBJS  := $(patsubst src/%.c,build/%.o,$(C_SRCS))
M_OBJ   := build/hm_macos.o
TARGET  := horsemountain

.PHONY: all clean test run

all: $(TARGET)

build:
	@mkdir -p build

build/%.o: src/%.c | build
	$(CC) $(CFLAGS) -c $< -o $@

$(M_OBJ): platform/macos/hm_macos.m | build
	$(CC) $(OBJCFL) -c $< -o $@

$(TARGET): $(C_OBJS) $(M_OBJ)
	$(CC) $^ $(LDFLAGS) -o $@

test: $(TARGET)
	./$(TARGET) --self-test ../slopes/g2.json

run: $(TARGET)
	./$(TARGET) ../slopes/g2.json

clean:
	rm -rf build $(TARGET)
