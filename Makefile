# nano-audio-lab: desktop build of core/, preview renders, tests, device check.
#
#   make            build the host tools
#   make preview    render all presets to out/ (11025 Hz, plus Glass E at 22050)
#   make retune     render live-retune demos to out/<slug>-retune.wav
#   make python     render the Python prototype to out/python/ for A/B listening
#   make seam       check every loop in out/ for clicks at the loop point
#   make test       run the host tests
#   make arm        compile core/ for the iPod (no link) and check it calls
#                   nothing outside libgcc
#   make all-checks test + preview + seam + arm
#   make clean

CC      ?= cc
CFLAGS  ?= -O2
CFLAGS  += -std=c99 -Wall -Wextra -Wpedantic -Wshadow -Icore
PYTHON  ?= python3

ARM_CC     := arm-none-eabi-gcc
ARM_NM     := arm-none-eabi-nm
# Same arch flags as NanoApps' sdk/hb_app.mk.
ARM_CFLAGS := -mcpu=cortex-a8 -mthumb -mfloat-abi=soft -mfpu=neon \
              -ffreestanding -fno-builtin -nostdlib -Os -std=c99 \
              -Wall -Wextra -Werror -Icore

CORE_SRC := $(wildcard core/*.c)
CORE_HDR := $(wildcard core/*.h)
ARM_OBJ  := $(patsubst core/%.c,build/arm/%.o,$(CORE_SRC))

.PHONY: tools preview retune python seam test arm all-checks clean

tools: build/drone_preview build/retune_demo build/seamcheck build/test_core

build/drone_preview: preview/drone_preview.c $(CORE_SRC) $(CORE_HDR) | build
	$(CC) $(CFLAGS) -o $@ preview/drone_preview.c $(CORE_SRC)

build/retune_demo: preview/retune_demo.c $(CORE_SRC) $(CORE_HDR) | build
	$(CC) $(CFLAGS) -o $@ preview/retune_demo.c $(CORE_SRC)

retune: build/retune_demo | out
	build/retune_demo -o out

build/seamcheck: preview/seamcheck.c | build
	$(CC) $(CFLAGS) -o $@ $<

build/test_core: tests/test_core.c $(CORE_SRC) $(CORE_HDR) | build
	$(CC) $(CFLAGS) -o $@ tests/test_core.c $(CORE_SRC) -lm

preview: build/drone_preview | out
	build/drone_preview -o out
	build/drone_preview -o out -r 22050 -t -22k glass-e

python: | out
	mkdir -p out/python/loops
	$(PYTHON) experiments/drone-prototype/drone.py out/python

seam: build/seamcheck
	@status=0; \
	for f in out/*-loop.wav out/python/loops/*.wav; do \
	  [ -f "$$f" ] || continue; \
	  build/seamcheck "$$f" || status=1; \
	done; exit $$status

test: build/test_core
	build/test_core

# Allowed from outside core/: libgcc helpers (__aeabi_*, soft float and 64-bit
# division) and the mem* functions the compiler may emit for struct copies,
# which NanoApps provides in sdk/freestanding.
arm: $(ARM_OBJ)
	@$(ARM_NM) --defined-only $(ARM_OBJ) | awk 'NF == 3 {print $$3}' | sort -u > build/arm/defined.txt; \
	undef=$$($(ARM_NM) -u $(ARM_OBJ) | awk 'NF == 2 {print $$2}' | sort -u \
	  | comm -23 - build/arm/defined.txt \
	  | grep -v -E '^(__aeabi_|memcpy$$|memset$$|memmove$$)' || true); \
	if [ -n "$$undef" ]; then echo "core/ needs symbols from outside:"; echo "$$undef"; exit 1; fi; \
	echo "core/ builds for the iPod and needs only libgcc helpers and mem*"

build/arm/%.o: core/%.c $(CORE_HDR) | build/arm
	$(ARM_CC) $(ARM_CFLAGS) -c -o $@ $<

all-checks: test preview seam arm

build build/arm out:
	mkdir -p $@

clean:
	rm -rf build out
