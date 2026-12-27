# Katie's dessen apps for CrossPoint: home screens, reading lists and
# BookFusion, ported from KatiePoint.
#
#   make                 build every app into build/<app>.bin
#   make sd              stage build/sd/plugins/<app>/ (copy into /plugins/ on the card)
#   make shots           desktop screenshots into build/shots/
#   make test            Saved and BookFusion against made-up cards
#
# Needs a dessen checkout (DESSEN) for the SDK and the desktop runner, and an
# RV32 GCC (PlatformIO's toolchain-riscv32-esp works).
DESSEN ?= ../dessen
RISCV ?= $(HOME)/.platformio/tools/toolchain-riscv32-esp/bin/riscv32-esp-elf-
MARCH ?= rv32im
APPFLAGS = -march=$(MARCH) -mabi=ilp32 -Os -ffreestanding -nostdlib -mno-relax \
           -fno-tree-loop-distribute-patterns -Wall -Wextra -Icommon -I$(DESSEN)/sdk -T $(DESSEN)/sdk/app.ld \
           -Wl,--no-warn-rwx-segments
APPS = bookshelf licorice readingnow groups saved tbr bfsync
RUNNER = $(DESSEN)/build/dessen

# What these leave free is Wi-Fi's: they ask for their own size and some stack.
# Compressed, for the same reason: that takes a firmware built with DVM_RVC=1.
# BookFusion is two programs in one folder, bfsync.c (app.bin) and sync.c.
build/bfsync.bin build/sync.bin: MARCH = rv32imc
build/bfsync.bin: APPFLAGS += -msave-restore -Wl,--defsym=APP_STACK=6144
build/sync.bin: APPFLAGS += -msave-restore -Wl,--defsym=APP_STACK=3584

all: $(APPS:%=build/%.bin) build/sync.bin

BUILD = $(RISCV)gcc $(APPFLAGS) $(DESSEN)/sdk/crt0.S $(DESSEN)/sdk/rt.c
HEADERS = $(wildcard */*.h) $(DESSEN)/sdk/crt0.S $(DESSEN)/sdk/rt.c
# Saved fills its 64 KB: this fails the build when less than 4 KB is left for its stack.
build/saved.bin: APPFLAGS += -Wl,--defsym=APP_STACK=4096
build/%.bin: %/*.c $(HEADERS)
	@mkdir -p build
	$(BUILD) $*/$*.c -lgcc -o build/$*.elf
	$(RISCV)objcopy -O binary build/$*.elf $@
	@$(RISCV)size build/$*.elf
build/sync.bin: bfsync/sync.c $(HEADERS)
	@mkdir -p build
	$(BUILD) $< -lgcc -o build/sync.elf
	$(RISCV)objcopy -O binary build/sync.elf $@
	@$(RISCV)size build/sync.elf

sd: all
	@for a in $(APPS); do mkdir -p build/sd/plugins/$$a; \
	  cp build/$$a.bin build/sd/plugins/$$a/app.bin; \
	  cp $$a/manifest.json $$a/README.md build/sd/plugins/$$a/; done
	cp build/sync.bin bfsync/plugin.js build/sd/plugins/bfsync/
	@echo staged build/sd/plugins/

# Screenshots: portrait and landscape, buttons board with PSRAM (fake covers),
# a C3-style board without PSRAM (no covers), and an empty shelf.
# Keys: n/p = Down/Up, c = Confirm (see dessen docs/building.md).
SHOT = DESSEN_FS_ROOT=$(CURDIR)/fixtures/shelf DESSEN_HINTS=1
# Licorice draws the date, so its clock is stopped at noon on 19 December 2026.
LICORICE = $(SHOT) DESSEN_NOW=1797681600 TZ=UTC
FULL = DESSEN_FS_ROOT=$(CURDIR)/fixtures/full DESSEN_HINTS=1
# A card with books of every kind and saved things on it, by
# tools/make_library.py and tools/make_saved.py.
LIBRARY = DESSEN_FS_ROOT=$(CURDIR)/fixtures/library DESSEN_HINTS=1 DESSEN_SCREEN=480x800
shots: all
	@mkdir -p build/shots
	echo "" | $(SHOT) DESSEN_PSRAM=1 DESSEN_COVERS=1 DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/portrait.png $(RUNNER) build/bookshelf.bin >/dev/null
	echo "<<pp" | $(SHOT) DESSEN_PSRAM=1 DESSEN_COVERS=1 DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/portrait-moved.png $(RUNNER) build/bookshelf.bin >/dev/null
	echo "" | $(SHOT) DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/portrait-nopsram.png $(RUNNER) build/bookshelf.bin >/dev/null
	echo "n" | $(SHOT) DESSEN_SCREEN=528x792 DESSEN_SNAPSHOT=build/shots/x3-nopsram-grid.png $(RUNNER) build/bookshelf.bin >/dev/null
	echo "" | $(SHOT) DESSEN_PSRAM=1 DESSEN_COVERS=1 DESSEN_SCREEN=800x480 DESSEN_SNAPSHOT=build/shots/landscape.png $(RUNNER) build/bookshelf.bin >/dev/null
	echo "" | DESSEN_FS_ROOT=$(CURDIR)/fixtures/empty DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/empty.png $(RUNNER) build/bookshelf.bin >/dev/null
	echo "" | $(LICORICE) DESSEN_PSRAM=1 DESSEN_COVERS=1 DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/licorice-portrait.png $(RUNNER) build/licorice.bin >/dev/null
	echo "p" | $(LICORICE) DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/licorice-nopsram.png $(RUNNER) build/licorice.bin >/dev/null
	echo ">" | $(LICORICE) DESSEN_SCREEN=528x792 DESSEN_SNAPSHOT=build/shots/licorice-x3.png $(RUNNER) build/licorice.bin >/dev/null
	echo "<" | $(LICORICE) DESSEN_PSRAM=1 DESSEN_COVERS=1 DESSEN_SCREEN=800x480 DESSEN_SNAPSHOT=build/shots/licorice-landscape.png $(RUNNER) build/licorice.bin >/dev/null
	echo "" | DESSEN_FS_ROOT=$(CURDIR)/fixtures/empty DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/licorice-empty.png $(RUNNER) build/licorice.bin >/dev/null
	echo "" | $(LIBRARY) DESSEN_SNAPSHOT=build/shots/saved-highlights.png $(RUNNER) build/saved.bin >/dev/null
	echo "nccnn" | $(LIBRARY) DESSEN_SNAPSHOT=build/shots/saved-text.png $(RUNNER) build/saved.bin >/dev/null
	echo "pcnc" | $(LIBRARY) DESSEN_SNAPSHOT=build/shots/saved-bookmarks.png $(RUNNER) build/saved.bin >/dev/null
	echo "pcc" | $(LIBRARY) DESSEN_SNAPSHOT=build/shots/saved-words.png $(RUNNER) build/saved.bin >/dev/null
	echo "t100,190;t100,300;" | $(LIBRARY) DESSEN_BOARD=touch DESSEN_SNAPSHOT=build/shots/saved-touch.png $(RUNNER) build/saved.bin >/dev/null
	echo "" | DESSEN_FS_ROOT=$(CURDIR)/fixtures/empty DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/saved-empty.png $(RUNNER) build/saved.bin >/dev/null
	echo "" | $(LIBRARY) DESSEN_SNAPSHOT=build/shots/tbr.png $(RUNNER) build/tbr.bin >/dev/null
	echo "c" | $(LIBRARY) DESSEN_SNAPSHOT=build/shots/tbr-book.png $(RUNNER) build/tbr.bin >/dev/null
	echo "pc" | $(LIBRARY) DESSEN_SNAPSHOT=build/shots/tbr-add.png $(RUNNER) build/tbr.bin >/dev/null
	echo "" | DESSEN_FS_ROOT=$(CURDIR)/fixtures/empty DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/tbr-empty.png $(RUNNER) build/tbr.bin >/dev/null
	echo "" | $(FULL) DESSEN_PSRAM=1 DESSEN_COVERS=1 DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/readingnow-portrait.png $(RUNNER) build/readingnow.bin >/dev/null
	echo "<n" | $(FULL) DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/readingnow-nopsram.png $(RUNNER) build/readingnow.bin >/dev/null
	echo "p" | $(FULL) DESSEN_SCREEN=528x792 DESSEN_SNAPSHOT=build/shots/readingnow-x3.png $(RUNNER) build/readingnow.bin >/dev/null
	echo "" | $(FULL) DESSEN_PSRAM=1 DESSEN_COVERS=1 DESSEN_SCREEN=800x480 DESSEN_SNAPSHOT=build/shots/readingnow-landscape.png $(RUNNER) build/readingnow.bin >/dev/null
	echo "" | DESSEN_FS_ROOT=$(CURDIR)/fixtures/empty DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/readingnow-empty.png $(RUNNER) build/readingnow.bin >/dev/null
	echo "pppppppp" | $(LIBRARY) DESSEN_SNAPSHOT=build/shots/readingnow-lines.png $(RUNNER) build/readingnow.bin >/dev/null
	echo "" | $(LIBRARY) DESSEN_SNAPSHOT=build/shots/groups-authors.png $(RUNNER) build/groups.bin >/dev/null
	@mkdir -p fixtures/library/app
	printf s > fixtures/library/app/open.txt; echo "nnc" | $(LIBRARY) DESSEN_SNAPSHOT=build/shots/groups-series.png $(RUNNER) build/groups.bin >/dev/null
	echo "" | DESSEN_FS_ROOT=$(CURDIR)/fixtures/empty DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/groups-empty.png $(RUNNER) build/groups.bin >/dev/null
	@ls build/shots

clean:
	rm -rf build

# Saved with long lists, and BookFusion against a made-up card and server, with
# every request logged.
build/test-%.bin: bfsync/%.c tests/log_requests.h $(HEADERS)
	@mkdir -p build
	$(BUILD) -march=rv32imc -msave-restore -Wl,--defsym=APP_STACK=$(STACK) -Wl,--defsym=APP_MEM=0x20000 -DLOG_REQUESTS -DSTACK=$(STACK) $< -lgcc -o build/test-$*.elf
	$(RISCV)objcopy -O binary build/test-$*.elf $@
build/test-bfsync.bin: STACK = 6144
build/test-sync.bin: STACK = 3584
test: all build/test-bfsync.bin build/test-sync.bin
	python3 tests/test_saved.py $(RUNNER) build/saved.bin build/test-card
	python3 tests/test_bfsync.py $(RUNNER)-rvc build/test-bfsync.bin build/test-sync.bin build/test build/shots/bfsync
.PHONY: all sd shots clean test
