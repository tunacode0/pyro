# Pyro-32 reference emulator. `make test` compares it with the RTL in Icarus.
CFLAGS = -std=c11 -O2 -Wall -Wextra -Wpedantic

pyro32emu: main.c pyro32.c pyro32.h
	$(CC) $(CFLAGS) -o $@ main.c pyro32.c

test:
	cd .. && python3 emu/difftest.py

clean:
	rm -f pyro32emu

.PHONY: test clean
