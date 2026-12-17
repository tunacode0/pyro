# Pyro-32 reference emulator and virtual platform.
#   make            CLI emulator (no devices), headless platform runner, SDL3 frontend
#   make test       device tests, native demos, RTL differential test
# The portable build for macOS, Linux and native Windows is CMake (see BUILDING.md);
# this Makefile remains for the Unix scripts that call it.
CFLAGS = -std=c11 -O2 -Wall -Wextra -Wpedantic
CORE = pyro32.c pyro32.h host.h host_posix.c
HOST = host_posix.c
PLATFORM = run.c platform.c audio.c debug.c $(CORE) platform.h audio.h audio/pyro_audio.h debug.h frontend.h ../pyro32/include/pyro_platform.h
SDL_CACHE = $(CURDIR)/../offline/tools/sdl3
ifneq ($(wildcard ../offline/tools/sdl3/lib/libSDL3.0.dylib),)
SDL_CFLAGS = -I"$(SDL_CACHE)/include"
SDL_LIBS = "$(SDL_CACHE)/lib/libSDL3.0.dylib" -Wl,-headerpad_max_install_names
else
SDL_CFLAGS ?= $(shell pkg-config --cflags sdl3 2>/dev/null || echo -I/opt/homebrew/include)
SDL_LIBS ?= $(shell pkg-config --libs sdl3 2>/dev/null || echo -L/opt/homebrew/lib -lSDL3)
endif

all: pyro32emu pyro32-run pyro32-sdl

pyro32emu: main.c $(CORE)
	$(CC) $(CFLAGS) -o $@ main.c pyro32.c

pyro32-run: frontend_headless.c $(PLATFORM)
	$(CC) $(CFLAGS) -o $@ run.c platform.c audio.c debug.c pyro32.c frontend_headless.c $(HOST)

pyro32-sdl: frontend_sdl.c $(PLATFORM)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -o $@ run.c platform.c audio.c debug.c pyro32.c frontend_sdl.c $(SDL_LIBS) $(HOST)
ifneq ($(wildcard ../offline/tools/sdl3/lib/libSDL3.0.dylib),)
	install_name_tool -change "$$(otool -D "$(SDL_CACHE)/lib/libSDL3.0.dylib" | tail -1)" "$(SDL_CACHE)/lib/libSDL3.0.dylib" $@
	codesign --force --sign - $@
endif

audio_test: audio_test.c audio.c audio.h audio/pyro_audio.h platform.c platform.h $(CORE)
	$(CC) $(CFLAGS) -o $@ audio_test.c audio.c platform.c pyro32.c $(HOST)

platform_devices_test: platform_devices_test.c platform.c platform.h ../pyro32/include/pyro_platform.h $(CORE)
	$(CC) $(CFLAGS) -o $@ platform_devices_test.c platform.c pyro32.c $(HOST)

test: all audio_test
	cd .. && python3 emu/platform_check.py && python3 emu/audio/audio_check.py && python3 emu/difftest.py

# Needs the IWAD; see validation/README.md. VALIDATE=all for the full ~10 minute run.
validate: all platform_devices_test
	cd .. && python3 emu/validation/validate.py $(or $(VALIDATE),quick)

clean:
	rm -f pyro32emu pyro32-run pyro32-sdl platform_devices_test audio_test

.PHONY: all test validate clean
