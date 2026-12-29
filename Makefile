CC = m68k-linux-gnu-gcc
HOSTCC ?= cc
USE_PVS ?= 1
BENCHMARK_SCENE ?= 0
TIMING_HUD ?= 1
RENDER_STEP ?= 2
PROFILE_STAGES ?= 3
RENDER_DISTANCE ?= 1024
RENDER_EYE_CULL ?= 1
DISPLAY_SCALE ?= 1
BOUNDS_RECIPROCAL ?= 0
INLINE_FLAT ?= 1
ASM_SCALER ?= 1
SCALE_TIMING ?= 0
SHORT_SPANS ?= 1
DRAW_PLANES ?= 1
OPEN_MOVERS ?= 1
PRECOMPILED_STAIRS ?= 1
STAIR_PACKETS ?= 1
STAIR_EDGES ?= 1
WALL_EDGES ?= 0
COMPILED_VIS ?= 0
PRECOMPILED_LOD ?= 0
OFFLINE_OCCLUSION ?= 0
STAIR_BLOCK ?= 0
STAIR_KERNEL ?= 0
SOLID_KERNEL ?= 0
CFLAGS = -m68000 -O2 -g -fomit-frame-pointer -fno-builtin -ffreestanding -Wall -Wextra -Werror -MMD -MP
CPPFLAGS = -DUSE_PVS=$(USE_PVS) -DBENCHMARK_SCENE=$(BENCHMARK_SCENE) -DTIMING_HUD=$(TIMING_HUD) -DRENDER_STEP=$(RENDER_STEP) -DRENDER_DISTANCE=$(RENDER_DISTANCE) -DRENDER_EYE_CULL=$(RENDER_EYE_CULL) -DDISPLAY_SCALE=$(DISPLAY_SCALE) -DBOUNDS_RECIPROCAL=$(BOUNDS_RECIPROCAL) -DINLINE_FLAT=$(INLINE_FLAT) -DASM_SCALER=$(ASM_SCALER) -DSCALE_TIMING=$(SCALE_TIMING) -DSHORT_SPANS=$(SHORT_SPANS) -DDRAW_PLANES=$(DRAW_PLANES) -DPRECOMPILED_STAIRS=$(PRECOMPILED_STAIRS) -DSTAIR_PACKETS=$(STAIR_PACKETS) -DSTAIR_EDGES=$(STAIR_EDGES) -DWALL_EDGES=$(WALL_EDGES) -DCOMPILED_VIS=$(COMPILED_VIS) -DPRECOMPILED_LOD=$(PRECOMPILED_LOD) -DSTAIR_BLOCK=$(STAIR_BLOCK) -DSTAIR_KERNEL=$(STAIR_KERNEL) -DSOLID_KERNEL=$(SOLID_KERNEL)
ifneq ($(filter 1 2 3,$(PROFILE_STAGES)),)
CPPFLAGS += -DPROFILE_STAGES=$(PROFILE_STAGES)
endif
OBJS = profile_clock.o stair_block_raster.o stair_block.o stair_kernel.o boot.o runtime.o tile_draw.o main.o presentation.o presentation_scale2.o timing.o world.o render.o trig_tables.o map_data.o depth_tables.o
CORE = world.c render.c stair_block.c trig_tables.c map_data.c depth_tables.c
HOSTFLAGS = -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
all: pvs.md
map_data.h: compile_map.py render_lists.py offline_visibility.py precompiled_lod.py map01.wad .map-config
	python3 -I compile_map.py --wad map01.wad --map MAP01 --render-distance $(RENDER_DISTANCE) --precompiled-lod $(PRECOMPILED_LOD) --offline-occlusion $(OFFLINE_OCCLUSION) --static-preview $(if $(filter 1,$(OPEN_MOVERS)),--open-movers,) --output $@ --report map_report.json
.map-config: FORCE
	@printf '%s\n' '$(OPEN_MOVERS) $(RENDER_DISTANCE) $(PRECOMPILED_LOD) $(OFFLINE_OCCLUSION)' | cmp -s - $@ || printf '%s\n' '$(OPEN_MOVERS) $(RENDER_DISTANCE) $(PRECOMPILED_LOD) $(OFFLINE_OCCLUSION)' > $@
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
boot.o: boot.s render_config.h .build-config
	$(CC) $(CPPFLAGS) -m68000 -x assembler-with-cpp -c $< -o $@
stair_block_raster.o: stair_block_raster.S .build-config
	$(CC) $(CPPFLAGS) -m68000 -c $< -o $@
stair_kernel.o: stair_kernel.S .build-config
	$(CC) $(CPPFLAGS) -m68000 -c $< -o $@
presentation_scale2.o: presentation_scale2.S .build-config
	$(CC) $(CPPFLAGS) -m68000 -c $< -o $@
%.o: %.s
	$(CC) -m68000 -c $< -o $@
%.o: %.c portal.h map_format.h .build-config
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
.build-config: FORCE
	@printf '%s\n' '$(CPPFLAGS) $(CFLAGS)' | cmp -s - $@ || printf '%s\n' '$(CPPFLAGS) $(CFLAGS)' > $@
test-host: test.c $(CORE) tile_flat_inline.h edge_tracer.h stair_kernel.h stair_block.h profile_clock.h render_profile.h map_format.h map_data.h fixed_math.h projection.h interpolation.h visibility.h render_config.h .build-config
	$(HOSTCC) $(filter -DPROFILE_STAGES=%,$(CPPFLAGS)) -DRENDER_STEP=$(RENDER_STEP) -DRENDER_DISTANCE=$(RENDER_DISTANCE) -DRENDER_EYE_CULL=$(RENDER_EYE_CULL) -DDISPLAY_SCALE=$(DISPLAY_SCALE) -DBOUNDS_RECIPROCAL=$(BOUNDS_RECIPROCAL) -DINLINE_FLAT=$(INLINE_FLAT) -DASM_SCALER=$(ASM_SCALER) -DSCALE_TIMING=$(SCALE_TIMING) -DSHORT_SPANS=$(SHORT_SPANS) -DDRAW_PLANES=$(DRAW_PLANES) -DPRECOMPILED_STAIRS=$(PRECOMPILED_STAIRS) -DSTAIR_PACKETS=$(STAIR_PACKETS) -DSTAIR_EDGES=$(STAIR_EDGES) -DWALL_EDGES=$(WALL_EDGES) -DCOMPILED_VIS=$(COMPILED_VIS) -DPRECOMPILED_LOD=$(PRECOMPILED_LOD) -DSTAIR_BLOCK=$(STAIR_BLOCK) -DSTAIR_KERNEL=$(STAIR_KERNEL) -DSOLID_KERNEL=$(SOLID_KERNEL) -DRENDER_TEST_REFERENCE=1 $(HOSTFLAGS) test.c $(CORE) -o $@
test-m68k: test.c $(CORE) tile_flat_inline.h edge_tracer.h stair_kernel.h stair_block.h profile_clock.h render_profile.h map_format.h map_data.h fixed_math.h projection.h interpolation.h visibility.h render_config.h runtime.s tile_draw.s stair_kernel.S stair_block_raster.S .build-config
	$(CC) $(filter -DPROFILE_STAGES=%,$(CPPFLAGS)) -DRENDER_STEP=$(RENDER_STEP) -DRENDER_DISTANCE=$(RENDER_DISTANCE) -DRENDER_EYE_CULL=$(RENDER_EYE_CULL) -DDISPLAY_SCALE=$(DISPLAY_SCALE) -DBOUNDS_RECIPROCAL=$(BOUNDS_RECIPROCAL) -DINLINE_FLAT=$(INLINE_FLAT) -DASM_SCALER=$(ASM_SCALER) -DSCALE_TIMING=$(SCALE_TIMING) -DSHORT_SPANS=$(SHORT_SPANS) -DDRAW_PLANES=$(DRAW_PLANES) -DPRECOMPILED_STAIRS=$(PRECOMPILED_STAIRS) -DSTAIR_PACKETS=$(STAIR_PACKETS) -DSTAIR_EDGES=$(STAIR_EDGES) -DWALL_EDGES=$(WALL_EDGES) -DCOMPILED_VIS=$(COMPILED_VIS) -DPRECOMPILED_LOD=$(PRECOMPILED_LOD) -DSTAIR_BLOCK=$(STAIR_BLOCK) -DSTAIR_KERNEL=$(STAIR_KERNEL) -DSOLID_KERNEL=$(SOLID_KERNEL) -m68000 -O2 -Wall -Wextra -Werror -DRENDER_TEST_REFERENCE=1 -static test.c $(CORE) runtime.s tile_draw.s stair_kernel.S stair_block_raster.S -o $@
test-presentation-host: test_presentation.c presentation.c presentation.h depth_tables.c .build-config
	$(HOSTCC) $(CPPFLAGS) $(HOSTFLAGS) test_presentation.c presentation.c depth_tables.c -o $@
test-presentation-m68k: test_presentation.c presentation.c presentation.h depth_tables.c presentation_scale2.S .build-config
	$(CC) $(CPPFLAGS) -m68000 -O2 -Wall -Wextra -Werror -static test_presentation.c presentation.c depth_tables.c presentation_scale2.S -o $@
test-presentation: test-presentation-host test-presentation-m68k
	./test-presentation-host > presentation-host.frames
	qemu-m68k ./test-presentation-m68k > presentation-m68k.frames
	cmp presentation-host.frames presentation-m68k.frames
	cat presentation-host.frames
test-stair-kernel: test_stair_kernel.c stair_kernel.S stair_kernel.h profile_clock.h render_profile.h edge_tracer.h depth_tables.c .build-config
	$(CC) $(CPPFLAGS) -m68000 -O2 -Wall -Wextra -Werror -static test_stair_kernel.c depth_tables.c stair_kernel.S -o $@
test-kernel: test-stair-kernel
	qemu-m68k ./test-stair-kernel
test-stair-block: test_stair_block.c stair_block_raster.S stair_block.h profile_clock.h render_profile.h map_format.h projection.h fixed_math.h depth_tables.c .build-config
	$(CC) $(filter-out -DSTAIR_BLOCK=%,$(CPPFLAGS)) -DSTAIR_BLOCK=1 -m68000 -O2 -Wall -Wextra -Werror -static test_stair_block.c depth_tables.c stair_block_raster.S -o $@
test-block: test-stair-block
	qemu-m68k ./test-stair-block
test: test-host test-m68k test-presentation test-kernel test-block
	python3 -I test_compile_map.py
	./test-host > host.frames
	qemu-m68k ./test-m68k > m68k.frames
	cmp host.frames m68k.frames
	cat host.frames
	@echo 'Host ASan/UBSan, visibility/occlusion comparisons and m68k parity: PASS'
test-all:
	$(MAKE) test RENDER_STEP=1 PROFILE_STAGES=$(PROFILE_STAGES)
	$(MAKE) test RENDER_STEP=2 PROFILE_STAGES=$(PROFILE_STAGES)
test-visibility:
	$(MAKE) test-all RENDER_DISTANCE=1024 RENDER_EYE_CULL=1
	$(MAKE) test-all RENDER_DISTANCE=0 RENDER_EYE_CULL=1
	$(MAKE) test-all RENDER_DISTANCE=0 RENDER_EYE_CULL=0
clean:
	$(RM) $(OBJS) $(OBJS:.o=.d) pvs.elf pvs.map pvs.md test-host test-m68k test-presentation-host test-presentation-m68k test-stair-kernel test-stair-block presentation-host.frames presentation-m68k.frames host.frames m68k.frames .build-config
FORCE:
.PHONY: all test test-block test-kernel test-presentation test-all test-visibility clean FORCE
-include $(OBJS:.o=.d)
