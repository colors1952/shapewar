# Shapewar build.
#   make          -> builds ./shapewar (uses system raylib if present, else builds it for you)
#   make test     -> headless tests of the sim + army code (needs only a C compiler)
#   make test-asan -> the same tests under AddressSanitizer + UBSan (gcc or clang)
#   make shapewar.exe -> Windows build, cross-compiled with mingw-w64 (own raylib copy)
CC      ?= cc
CFLAGS  ?= -O2 -std=c11 -Wall -Wextra
CORE     = src/world.c src/sim.c src/armycode.c src/lobby.c src/settings.c src/campaign.c src/campaign_data.c
HEADERS  = src/world.h src/sim.h src/armycode.h src/lobby.h src/settings.h src/campaign.h src/rng.h
TESTS    = src/test.c src/test_campaign.c
GAME     = src/main.c src/menu.c src/place.c src/sandbox.c src/home.c src/levels.c src/fight.c src/board.c src/card.c src/anim.c src/draw.c $(CORE)
GAME_HEADERS = src/game.h src/board.h src/card.h src/anim.h src/draw.h $(HEADERS)

RAYLIB_VER  = 5.5
RAYLIB_URL  = https://github.com/raysan5/raylib.git
RAYLIB_DIR  = third_party/raylib
RAYLIB_LIB  = $(RAYLIB_DIR)/src/libraylib.a

# raylib builds its objects in-tree, so the Windows build needs its own checkout
WIN_CC         = x86_64-w64-mingw32-gcc
WIN_RAYLIB_DIR = third_party/raylib-win
WIN_RAYLIB_LIB = $(WIN_RAYLIB_DIR)/src/libraylib.a

SYS_CFLAGS := $(shell pkg-config --cflags raylib 2>/dev/null)
SYS_LIBS   := $(shell pkg-config --libs raylib 2>/dev/null)

ifneq ($(SYS_LIBS),)
  GAME_CFLAGS = $(SYS_CFLAGS)
  GAME_LIBS   = $(SYS_LIBS) -lm
  GAME_DEPS   =
else
  GAME_CFLAGS = -I$(RAYLIB_DIR)/src
  GAME_LIBS   = $(RAYLIB_LIB) -lGL -lm -lpthread -ldl -lrt -lX11
  GAME_DEPS   = $(RAYLIB_LIB)
endif

shapewar: $(GAME) $(GAME_HEADERS) $(GAME_DEPS)
	$(CC) $(CFLAGS) $(GAME_CFLAGS) -o $@ $(GAME) $(GAME_LIBS)

# no system raylib: fetch + build it once, locally, inside this folder
$(RAYLIB_LIB):
	mkdir -p third_party
	[ -d $(RAYLIB_DIR) ] || git clone --depth 1 --branch $(RAYLIB_VER) $(RAYLIB_URL) $(RAYLIB_DIR)
	$(MAKE) -C $(RAYLIB_DIR)/src PLATFORM=PLATFORM_DESKTOP

# -mwindows: GUI app, no console window opens next to the game
shapewar.exe: $(GAME) $(GAME_HEADERS) $(WIN_RAYLIB_LIB)
	$(WIN_CC) $(CFLAGS) -I$(WIN_RAYLIB_DIR)/src -o $@ $(GAME) \
		$(WIN_RAYLIB_LIB) -static -mwindows -lopengl32 -lgdi32 -lwinmm

$(WIN_RAYLIB_LIB):
	mkdir -p third_party
	[ -d $(WIN_RAYLIB_DIR) ] || git clone --depth 1 --branch $(RAYLIB_VER) $(RAYLIB_URL) $(WIN_RAYLIB_DIR)
	$(MAKE) -C $(WIN_RAYLIB_DIR)/src PLATFORM=PLATFORM_DESKTOP OS=Windows_NT PLATFORM_SHELL=sh \
		CC=$(WIN_CC) AR=x86_64-w64-mingw32-ar

shapetest: $(TESTS) src/test.h $(CORE) $(HEADERS)
	$(CC) $(CFLAGS) -o $@ $(TESTS) $(CORE)

test: shapetest
	./shapetest

shapetest-asan: $(TESTS) src/test.h $(CORE) $(HEADERS)
	$(CC) $(CFLAGS) -g -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ $(TESTS) $(CORE)

test-asan: shapetest-asan
	./shapetest-asan

clean:
	rm -f shapewar shapewar.exe shapetest shapetest-asan

.PHONY: test test-asan clean
