CC = m68k-linux-gnu-gcc
HOSTCC ?= cc
USE_PVS ?= 1
BENCHMARK_SCENE ?= 0
TIMING_HUD ?= 1
RENDER_STEP ?= 2
PROFILE_STAGES ?= 0
CFLAGS = -m68000 -O2 -g -fomit-frame-pointer -fno-builtin -ffreestanding -Wall -Wextra -Werror -MMD -MP
CPPFLAGS = -DUSE_PVS=$(USE_PVS) -DBENCHMARK_SCENE=$(BENCHMARK_SCENE) -DTIMING_HUD=$(TIMING_HUD) -DRENDER_STEP=$(RENDER_STEP)
ifeq ($(PROFILE_STAGES),1)
CPPFLAGS += -DPROFILE_STAGES=1
endif
OBJS = boot.o runtime.o tile_draw.o main.o timing.o world.o render.o trig_tables.o map_data.o depth_tables.o
CORE = world.c render.c trig_tables.c map_data.c depth_tables.c
HOSTFLAGS = -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
all: pvs.md
map_data.h: compile_map.py map01.wad
	python3 -I compile_map.py --wad map01.wad --map MAP01 --static-preview --output $@ --report map_report.json
map_data.c: map_data.h
	printf '#include "map_data.h"\n' > $@
depth_tables.c: gen_tables.py
	python3 -I $< $@
pvs.elf: $(OBJS) linker.ld
	$(CC) -m68000 -nostdlib -Wl,--build-id=none,-T,linker.ld,--oformat=elf32-m68k,-Map,pvs.map $(OBJS) -o $@
	m68k-linux-gnu-size $@
pvs.md: pvs.elf fix_rom.py
	m68k-linux-gnu-objcopy -O binary $< $@
	python3 -I fix_rom.py $@
boot.o: boot.s render_config.h
	$(CC) -m68000 -x assembler-with-cpp -c $< -o $@
%.o: %.s
	$(CC) -m68000 -c $< -o $@
%.o: %.c portal.h map_format.h .build-config
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
.build-config: FORCE
	@printf '%s\n' '$(CPPFLAGS) $(CFLAGS)' | cmp -s - $@ || printf '%s\n' '$(CPPFLAGS) $(CFLAGS)' > $@
test-host: test.c $(CORE) map_data.h fixed_math.h projection.h .build-config
	$(HOSTCC) -DRENDER_STEP=$(RENDER_STEP) $(HOSTFLAGS) test.c $(CORE) -o $@
test-m68k: test.c $(CORE) map_data.h fixed_math.h projection.h runtime.s tile_draw.s .build-config
	$(CC) -DRENDER_STEP=$(RENDER_STEP) -m68000 -O2 -Wall -Wextra -Werror -static test.c $(CORE) runtime.s tile_draw.s -o $@
test: test-host test-m68k
	python3 -I test_compile_map.py
	./test-host > host.frames
	qemu-m68k ./test-m68k > m68k.frames
	cmp host.frames m68k.frames
	cat host.frames
	@echo 'Host ASan/UBSan, exact PVS on/off and m68k parity: PASS'
test-all:
	$(MAKE) test RENDER_STEP=1 PROFILE_STAGES=0
	$(MAKE) test RENDER_STEP=2 PROFILE_STAGES=0
clean:
	$(RM) $(OBJS) $(OBJS:.o=.d) pvs.elf pvs.map pvs.md test-host test-m68k host.frames m68k.frames .build-config
FORCE:
.PHONY: all test test-all clean FORCE
-include $(OBJS:.o=.d)
