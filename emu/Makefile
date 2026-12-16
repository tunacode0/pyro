# Pyro-32 reference emulator and virtual platform.
#   make            CLI emulator (no devices)
#   make test       RTL differential test and platform device tests
CFLAGS = -std=c11 -O2 -Wall -Wextra -Wpedantic
CORE = pyro32.c pyro32.h

pyro32emu: main.c $(CORE)
	$(CC) $(CFLAGS) -o $@ main.c pyro32.c

platform_devices_test: platform_devices_test.c platform.c platform.h $(CORE)
	$(CC) $(CFLAGS) -o $@ platform_devices_test.c platform.c pyro32.c

test: platform_devices_test
	./platform_devices_test
	cd .. && python3 emu/difftest.py

clean:
	rm -f pyro32emu platform_devices_test

.PHONY: test clean
