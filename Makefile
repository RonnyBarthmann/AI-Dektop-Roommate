# AI Desktop Roommate - Makefile (Linux / X11)
#
#   make            build ./ai-desktop-roommate
#   make test       run the offline tests (parser tests + headless rendering)
#   make clean
#
# Dependencies (Debian/Ubuntu):  sudo apt install build-essential libx11-dev libxext-dev libcairo2-dev
# Windows (MinGW-w64, experimental): make PLATFORM=win

CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -pthread
PLATFORM ?= x11

SRC_CORE = src/common.c src/json.c src/http.c src/props.c src/cmd.c src/figure.c src/figphys.c \
           src/figdraw.c src/world.c src/prompt.c src/llm.c src/ui.c
BIN     = ai-desktop-roommate

ifeq ($(PLATFORM),x11)
  SRC_PLAT = src/platform_x11.c
  LIBS = $(shell pkg-config --libs cairo x11 xext) -lm -pthread -ldl
  CFLAGS += $(shell pkg-config --cflags cairo x11 xext)
endif

all: $(BIN)

$(BIN): $(SRC_CORE) $(SRC_PLAT) src/main.c $(wildcard src/*.h)
	$(CC) $(CFLAGS) $(SRC_CORE) $(SRC_PLAT) src/main.c -o $@ $(LIBS)

# ---- tests (no display needed) ----
TESTBIN = build/test_parsers

build:
	mkdir -p build

SRC_TEST = $(filter-out src/ui.c src/llm.c src/prompt.c src/world.c,$(SRC_CORE))

$(TESTBIN): tests/test_parsers.c $(SRC_TEST) | build
	$(CC) $(CFLAGS) tests/test_parsers.c $(SRC_TEST) -o $@ $(shell pkg-config --libs --cflags cairo) -lm -pthread

build/figshot: tools/figshot.c src/figure.c src/figphys.c src/figdraw.c src/common.c | build
	$(CC) $(CFLAGS) $^ -o $@ $(shell pkg-config --libs --cflags cairo) -lm

test: $(TESTBIN) $(BIN)
	./$(TESTBIN)
	./$(BIN) --headless build/headless.png --script tests/scene_cozy.dsl --seconds 8 --snap-every 2

clean:
	rm -rf build $(BIN)

.PHONY: all test clean
