# Pyro-32 reference emulator and virtual platform.
#   make            CLI emulator (no devices), headless platform runner, SDL3 frontend
#   make test       device tests, native demos, RTL differential test
CFLAGS = -std=c11 -O2 -Wall -Wextra -Wpedantic
CORE = pyro32.c pyro32.h
PLATFORM = run.c platform.c debug.c $(CORE) platform.h debug.h frontend.h
SDL_CFLAGS ?= $(shell pkg-config --cflags sdl3 2>/dev/null || echo -I/opt/homebrew/include)
SDL_LIBS ?= $(shell pkg-config --libs sdl3 2>/dev/null || echo -L/opt/homebrew/lib -lSDL3)

all: pyro32emu pyro32-run pyro32-sdl

pyro32emu: main.c $(CORE)
	$(CC) $(CFLAGS) -o $@ main.c pyro32.c

pyro32-run: frontend_headless.c $(PLATFORM)
	$(CC) $(CFLAGS) -o $@ run.c platform.c debug.c pyro32.c frontend_headless.c -lz

pyro32-sdl: frontend_sdl.c $(PLATFORM)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -o $@ run.c platform.c debug.c pyro32.c frontend_sdl.c $(SDL_LIBS) -lz

platform_devices_test: platform_devices_test.c platform.c platform.h $(CORE)
	$(CC) $(CFLAGS) -o $@ platform_devices_test.c platform.c pyro32.c

test:
	cd .. && python3 emu/platform_check.py && python3 emu/difftest.py

clean:
	rm -f pyro32emu pyro32-run pyro32-sdl platform_devices_test

.PHONY: all test clean
