# ==============================================================================
# PIC64GX Bare-Metal Application Makefile
# ==============================================================================

TARGET ?= pic64gx_app
BOARD  ?= $(if $(board),$(board),pic64gx-curiosity-kit)

# Infer MEM_TARGET automatically from convenience goals when not set explicitly
ifeq ($(origin MEM_TARGET), undefined)
    ifneq ($(filter lim-debug debug debug-lim,$(MAKECMDGOALS)),)
        MEM_TARGET := lim-debug
    else ifneq ($(filter ddr-debug debug-ddr,$(MAKECMDGOALS)),)
        MEM_TARGET := ddr-debug
    else ifneq ($(filter ddr-release,$(MAKECMDGOALS)),)
        MEM_TARGET := ddr-release
    else ifneq ($(filter envm envm-lim program-envm-lim,$(MAKECMDGOALS)),)
        MEM_TARGET := envm-lim
    else
        MEM_TARGET := lim-debug
    endif
endif

BOARD_DIR        := boards/$(BOARD)
AVAILABLE_BOARDS := $(notdir $(wildcard boards/*))
ifeq ($(wildcard $(BOARD_DIR)),)
    $(error Board '$(BOARD_DIR)' not found! Available: $(AVAILABLE_BOARDS))
endif

# 1. Toolchain & Board Configuration
include toolchain.mk

DIE             ?= pic64gx
PACKAGE         ?= FCSG325
STDIO_UART      ?= 4
CONFIG_OUT_DIR  ?= $(BOARD_DIR)

-include $(BOARD_DIR)/board.mk

# Fallbacks if a custom board.mk omits optional hooks
OPENOCD ?= C:/Microchip/xpack-openocd-0.12.0-4/bin/openocd.exe
BOARD_SRCS_C     ?= $(wildcard $(BOARD_DIR)/*.c)
BOARD_INC_DIRS   ?= $(BOARD_DIR)
OPENOCD_CFG      ?= -c "set DEVICE pic64gx" -f board/microchip_pic64gx_curiosity.cfg

BUILD_TIMESTAMP ?= $(shell $(PYTHON) -c "import datetime; print(datetime.datetime.now().strftime('%Y-%m-%d %H:%M:%S'))" 2>/dev/null || date +"%Y-%m-%d %H:%M:%S")

# 2. Memory Target Configuration
NEEDS_HSS_PAYLOAD := 0
LINKER_DIR        := $(BOARD_DIR)/platform_config/linker

ifeq ($(MEM_TARGET),lim-debug)
    BUILD_DIR     := build/$(BOARD)/lim-debug
    PROJ_CONF    ?= proj.conf
    AUTOCONF_GEN := tools/gen_autoconf.py
    AUTOCONF_H   := $(BUILD_DIR)/autoconf.h
    CONFIG_DIR    := lim-debug
    LINKER_SCRIPT := $(LINKER_DIR)/mpfs-lim.ld
    TARGET_DEFS   := -DMEM_TARGET_LIM
    OPT_LEVEL     ?= -Og
else ifeq ($(MEM_TARGET),lim-release)
    BUILD_DIR     := build/$(BOARD)/lim-release
    PROJ_CONF    ?= proj.conf
    AUTOCONF_GEN := tools/gen_autoconf.py
    AUTOCONF_H   := $(BUILD_DIR)/autoconf.h
    CONFIG_DIR    := lim-release
    LINKER_SCRIPT := $(LINKER_DIR)/mpfs-lim.ld
    TARGET_DEFS   := -DMEM_TARGET_LIM
    OPT_LEVEL     ?= -O2
    NEEDS_HSS_PAYLOAD := 1
else ifeq ($(MEM_TARGET),ddr-debug)
    BUILD_DIR     := build/$(BOARD)/ddr-debug
    PROJ_CONF    ?= proj.conf
    AUTOCONF_GEN := tools/gen_autoconf.py
    AUTOCONF_H   := $(BUILD_DIR)/autoconf.h
    CONFIG_DIR    := ddr-debug
    LINKER_SCRIPT := $(LINKER_DIR)/mpfs-ddr-loaded-by-boot-loader.ld
    TARGET_DEFS   := -DMEM_TARGET_DDR
    OPT_LEVEL     ?= -Og
else ifeq ($(MEM_TARGET),ddr-release)
    BUILD_DIR     := build/$(BOARD)/ddr-release
    PROJ_CONF    ?= proj.conf
    AUTOCONF_GEN := tools/gen_autoconf.py
    AUTOCONF_H   := $(BUILD_DIR)/autoconf.h
    CONFIG_DIR    := ddr-release
    LINKER_SCRIPT := $(LINKER_DIR)/mpfs-ddr-loaded-by-boot-loader.ld
    TARGET_DEFS   := -DMEM_TARGET_DDR
    OPT_LEVEL     ?= -O2
    NEEDS_HSS_PAYLOAD := 1
else ifeq ($(MEM_TARGET),envm-lim)
    BUILD_DIR     := build/$(BOARD)/envm-lim
    PROJ_CONF    ?= proj.conf
    AUTOCONF_GEN := tools/gen_autoconf.py
    AUTOCONF_H   := $(BUILD_DIR)/autoconf.h
    CONFIG_DIR    := envm-scratchpad-release
    LINKER_SCRIPT := $(LINKER_DIR)/mpfs-envm-lma-scratchpad-vma.ld
    TARGET_DEFS   := -DMEM_TARGET_LIM
    OPT_LEVEL     ?= -O2
else
    $(error Unknown MEM_TARGET='$(MEM_TARGET)'. Valid: lim-debug, lim-release, ddr-debug, ddr-release, envm-lim)
endif

# 3. Compiler & Linker Flags
-include middleware/middleware.mk

ARCH_FLAGS := -march=rv64imafdc_zicsr_zifencei -mabi=lp64d -mcmodel=medany \
              -msmall-data-limit=8 -mstrict-align -mno-save-restore

INCLUDE_DIRS := . \
                $(BUILD_DIR) \
                application \
                application/inc \
                $(BOARD_DIR)/platform_config/$(CONFIG_DIR) \
                $(BOARD_DIR)/platform_config/$(CONFIG_DIR)/pic64gx_hal_config \
                $(BOARD_DIR)/platform_config/$(CONFIG_DIR)/mpfs_hal_config \
                $(BOARD_DIR)/platform_config \
                $(BOARD_DIR)/platform_config/pic64gx_hal_config \
                $(BOARD_DIR)/platform_config/mpfs_hal_config \
                $(BOARD_INC_DIRS) \
                $(BOARD_DIR)/bsp_config \
                $(BOARD_DIR)/pic64gx_hal_config \
                $(BOARD_DIR)/drivers_config \
                $(BOARD_DIR)/drivers_config/coreplex \
                platform \
                platform/drivers \
                platform/drivers/mss \
                platform/pic64gx_hal \
                platform/pic64gx_hal/common \
                platform/hal \
                $(MIDDLEWARE_INC_DIRS) \
                platform/platform_config_reference\
                middleware/lvgl \
				middleware/lvgl/src\
                middleware/lvgl/demos/widgets\
				middleware/ili9488 \
				middleware/mXT336U

DISPLAY_SRCS_C := middleware/ili9488/ILI9488.c \
                  middleware/mXT336U/mXT336U.c \
                  $(wildcard application/fonts/*.c)

COMMON_FLAGS := $(ARCH_FLAGS) $(OPT_LEVEL) -g3 -fmessage-length=0 -fsigned-char \
                -ffunction-sections -fdata-sections -std=gnu11

CFLAGS += $(COMMON_FLAGS) -Wall -Wextra \
          --specs=nano.specs $(BOARD_CFLAGS) $(TARGET_DEFS) \
          -DBOARD_NAME="\"$(BOARD)\"" \
          -DMPFS_TARGET_DIE="\"$(DIE)\"" \
          -DMPFS_TARGET_PACKAGE="\"$(PACKAGE)\"" \
          -DBUILD_TIMESTAMP="\"$(BUILD_TIMESTAMP)\"" \
          $(addprefix -I, $(INCLUDE_DIRS))

ASFLAGS += $(COMMON_FLAGS) -x assembler-with-cpp \
           $(BOARD_CFLAGS) $(TARGET_DEFS) \
           $(addprefix -I, $(INCLUDE_DIRS))

LDFLAGS := $(ARCH_FLAGS) $(OPT_LEVEL) -g3 -nostartfiles -T $(LINKER_SCRIPT) \
           -Wl,-Map=$(BUILD_DIR)/$(TARGET).map -Wl,--gc-sections \
           -Wl,-allow-multiple-definition \
           --specs=nano.specs --specs=nosys.specs

ifeq ($(findstring riscv-none-elf,$(CROSS_COMPILE)),riscv-none-elf)
    LDFLAGS += -Wl,--no-warn-rwx-segments
endif

LDLIBS := -lm

GENERATED_LD := $(BUILD_DIR)/generated-linker.ld

LDFLAGS := $(ARCH_FLAGS) $(OPT_LEVEL) -g3 -nostartfiles -T $(GENERATED_LD) \
           -Wl,-Map=$(BUILD_DIR)/$(TARGET).map -Wl,--gc-sections \
           -Wl,-allow-multiple-definition -Wl,--no-warn-rwx-segments \
           --specs=nano.specs --specs=nosys.specs

# 4. Sources & Objects
APP_SRCS_C := $(BOARD_SRCS_C) \
              $(wildcard application/*.c) \
              $(wildcard application/hart*/*.c)

DRIVER_SRCS_C := platform/drivers/mss/mss_mmuart/mss_uart.c \
                 platform/drivers/mss/mss_gpio/mss_gpio.c \
                 $(wildcard platform/drivers/mss/mss_i2c/mss_i2c.c) \
                 $(wildcard platform/drivers/mss/mss_spi/mss_spi.c) \
                 $(wildcard platform/drivers/mss/mss_sys_services/mss_sys_services.c)

HAL_SRCS_C := platform/pic64gx_hal/startup_gcc/newlib_stubs.c \
              platform/pic64gx_hal/startup_gcc/system_startup.c \
              $(wildcard platform/pic64gx_hal/common/*.c) \
              $(wildcard platform/pic64gx_hal/common/nwc/*.c) \
              $(wildcard platform/hal/*.c)

LVGL_SRCS_C := \
				$(wildcard middleware/lvgl/src/*.c) \
				$(wildcard middleware/lvgl/src/core/*.c) \
				$(wildcard middleware/lvgl/src/display/*.c) \
				$(wildcard middleware/lvgl/src/draw/*.c) \
				$(wildcard middleware/lvgl/src/draw/*/*.c) \
				$(wildcard middleware/lvgl/src/draw/*/*/*.c) \
				$(wildcard middleware/lvgl/src/draw/*/*/*/*.c) \
				$(wildcard middleware/lvgl/src/font/*.c) \
				$(wildcard middleware/lvgl/src/indev/*.c) \
				$(wildcard middleware/lvgl/src/layouts/*.c) \
				$(wildcard middleware/lvgl/src/layouts/*/*.c) \
				$(wildcard middleware/lvgl/src/libs/*.c) \
				$(wildcard middleware/lvgl/src/libs/*/*.c) \
				$(wildcard middleware/lvgl/src/libs/*/*/*.c) \
				$(wildcard middleware/lvgl/src/misc/*.c) \
				$(wildcard middleware/lvgl/src/misc/*/*.c) \
				$(wildcard middleware/lvgl/src/osal/*.c) \
				$(wildcard middleware/lvgl/src/others/*.c) \
				$(wildcard middleware/lvgl/src/others/*/*.c) \
				$(wildcard middleware/lvgl/src/stdlib/*.c) \
				$(wildcard middleware/lvgl/src/stdlib/*/*.c) \
				$(wildcard middleware/lvgl/src/themes/*.c) \
				$(wildcard middleware/lvgl/src/themes/*/*.c) \
				$(wildcard middleware/lvgl/src/tick/*.c) \
				$(wildcard middleware/lvgl/src/widgets/*.c) \
				$(wildcard middleware/lvgl/src/widgets/*/*.c)\
				$(wildcard middleware/lvgl/demos/music/*.c)\
				$(wildcard middleware/lvgl/demos/music/*/*.c)\
				$(wildcard middleware/lvgl/demos/music/*/*/*.c)\
				$(wildcard middleware/lvgl/demos/widgets/*.c)\
				$(wildcard middleware/lvgl/demos/widgets/*/*.c)\
				$(wildcard middleware/lvgl/demos/widgets/*/*/*.c)\
				$(wildcard middleware/lvgl/src/misc/*/*/*.c)\
				$(wildcard middleware/lvgl/demos/lv_demos.c)

LVGL_CORE_REQUIRED_SRCS := \
   						middleware/lvgl/src/fs/lv_fs.c \
   						middleware/lvgl/src/image/lv_image_decoder.c \
    					middleware/lvgl/src/image/lv_bin_decoder.c \
    					middleware/lvgl/src/font/fmt_txt/lv_font_fmt_txt.c


SRCS_C := $(sort $(APP_SRCS_C) $(DISPLAY_SRCS_C) $(DRIVER_SRCS_C) $(HAL_SRCS_C) $(LVGL_SRCS_C) $(LVGL_CORE_REQUIRED_SRCS) )

SRCS_ASM := $(sort \
    $(wildcard platform/hal/*.S) \
    $(wildcard platform/pic64gx_hal/startup_gcc/*.S))

OBJS := $(patsubst %.c, $(BUILD_DIR)/%.o, $(SRCS_C)) \
        $(patsubst %.S, $(BUILD_DIR)/%.o, $(SRCS_ASM))

ELF_FILE     := $(BUILD_DIR)/$(TARGET).elf
BIN_FILE     := $(BUILD_DIR)/$(TARGET).bin
HEX_FILE     := $(BUILD_DIR)/$(TARGET).hex
FBI_FILE     := $(BUILD_DIR)/$(TARGET).fbi
PAYLOAD_FILE := $(BUILD_DIR)/$(TARGET)-payload.bin

BASE_ARTIFACTS := $(ELF_FILE) $(BIN_FILE) $(HEX_FILE) $(FBI_FILE)
ALL_ARTIFACTS  := $(BASE_ARTIFACTS) $(if $(filter 1,$(NEEDS_HSS_PAYLOAD)),$(PAYLOAD_FILE))

# 5. Core Build Rules
.PHONY: all clean banner generate_headers show_size memusage help \
        lim-debug lim-release ddr-debug ddr-release envm-lim \
        program-envm-lim program-job openocd debug debug-lim debug-ddr

all: banner generate_headers $(ALL_ARTIFACTS) show_size

banner:
	@echo "========================================================================"
	@echo "  PIC64GX | Board: $(BOARD) | Target: $(MEM_TARGET) ($(OPT_LEVEL))"
	@echo "  Linker: $(LINKER_SCRIPT)"
	@echo "========================================================================"

generate_headers:
	@if [ -d "$(XML_CONFIG_DIR)" ] && [ -f "$(SOC_GEN_SCRIPT)" ]; then \
		$(PYTHON) $(SOC_GEN_SCRIPT) $(XML_CONFIG_DIR) $(CONFIG_OUT_DIR); \
	fi


$(AUTOCONF_H): $(PROJ_CONF) $(AUTOCONF_GEN)
	@echo " [CFG] $(PROJ_CONF) -> $@"
	@$(PYTHON) $(AUTOCONF_GEN) $(PROJ_CONF) $@

$(OBJS): $(AUTOCONF_H) | generate_headers

# Suppress vendor warnings in platform/ and lwip/ while keeping -Wall -Wextra on app code
$(BUILD_DIR)/platform/%.o $(BUILD_DIR)/middleware/lwip/%.o: CFLAGS += -w

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	@echo " [CC]  $<"
	@$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.S
	@mkdir -p $(dir $@)
	@echo " [AS]  $<"
	@$(AS) $(ASFLAGS) -c $< -o $@

$(GENERATED_LD): $(LINKER_SCRIPT) $(AUTOCONF_H) | generate_headers
	@mkdir -p $(dir $@)
	@echo " [PP]  $< -> $@"
	@$(CC) -E -P -x c -include $(AUTOCONF_H) $(TARGET_DEFS) $(addprefix -I, $(INCLUDE_DIRS)) $< -o $@

 #$(ELF_FILE): $(OBJS) $(GENERATED_LD)
#	@echo " [LD]  $@"
#	@$(LD) $(OBJS) $(LDFLAGS) -o $@ $(LDLIBS)

# Linker response file
LINK_RSP := $(BUILD_DIR)/$(TARGET)_linker.rsp

$(ELF_FILE): $(OBJS) $(GENERATED_LD)
	@echo " [LD]  $@"
	$(file >$(LINK_RSP),$(foreach obj,$(OBJS),$(obj)$(newline)))
	$(file >>$(LINK_RSP),$(subst $(space),$(newline),$(strip $(LDFLAGS))))
	$(file >>$(LINK_RSP),-o $@)
	$(file >>$(LINK_RSP),$(LDLIBS))
	@echo " [LD]  Using response file: $(LINK_RSP)"
	@$(LD) @"$(LINK_RSP)"

$(BIN_FILE): $(ELF_FILE)
	@$(OBJCOPY) -O binary $< $@

$(HEX_FILE): $(ELF_FILE)
	@$(OBJCOPY) -O ihex $< $@

$(FBI_FILE): $(BIN_FILE)
	@$(CRCFBIGEN) $< -o $@ --fbi --little

show_size: $(ELF_FILE)
	@echo ""
	@$(SIZE) --format=sysv --totals --radix=16 $<

memusage: $(ELF_FILE)
	@$(MEMUSAGE) $< $(GENERATED_LD) $(patsubst %-,%,$(CROSS_COMPILE))

# 6. HSS Payload Generation (lim-release & ddr-release targets)
$(HSS_PAYLOAD_GEN):
ifeq ($(HOST_OS),Windows)
	@if [ ! -f "$@" ]; then echo "[ERROR] '$(HSS_PAYLOAD_GEN)' not found!"; exit 1; fi
else
	@$(MAKE) -C $(HSS_PAYLOAD_GEN_DIR)
endif

$(BUILD_DIR)/payload.yaml: $(ELF_FILE)
	@mkdir -p $(dir $@)
	@ENTRY=$$($(READELF) -h $< | awk '/Entry point address:/ {print $$4}'); \
	printf "set-name: 'PIC64GX-HSS::$(TARGET)'\n\nhart-entry-points: {\n  u54_1: '%s',\n  u54_2: '%s',\n  u54_3: '%s',\n  u54_4: '%s'\n}\n\npayloads:\n  %s:\n    owner-hart: u54_1\n    secondary-hart: u54_2\n    secondary-hart: u54_3\n    secondary-hart: u54_4\n    priv-mode: prv_m\n    skip-opensbi: true\n    payload-name: \"%s\"\n" \
	"$$ENTRY" "$$ENTRY" "$$ENTRY" "$$ENTRY" "$<" "$(TARGET)" > $@

$(PAYLOAD_FILE): $(ELF_FILE) $(BUILD_DIR)/payload.yaml $(HSS_PAYLOAD_GEN)
	@echo " [HSS] Generating boot payload: $@"
	@$(HSS_PAYLOAD_GEN) -c $(BUILD_DIR)/payload.yaml $@

# 7. Build, Flash & JTAG Debug Workflows
lim-debug lim-release ddr-debug ddr-release envm-lim:
	@$(MAKE) BOARD=$(BOARD) PROJ_CONF=$(PROJ_CONF) MEM_TARGET=$@ all

program-envm-lim:
	@$(MAKE) BOARD=$(BOARD) PROJ_CONF=$(PROJ_CONF) MEM_TARGET=envm-lim all
	$(MPFS_BOOTMODE_PROGRAMMER) --bootmode 1 --die $(DIE) --package $(PACKAGE) --workdir $(CURDIR)/build/$(BOARD)/envm-lim

program-job:
	@if [ ! -f "$(JOB_FILE)" ]; then echo "[ERROR] Job file '$(JOB_FILE)' not found!"; exit 1; fi
	@mkdir -p build/fp_job
	@printf "create_job_project -job_project_location {$(CURDIR)/build/fp_job} -job_file {$(CURDIR)/$(JOB_FILE)} -overwrite 1\nrun_selected_actions\nclose_project\n" > build/fp_job/program_job.tcl
	$(FPEXPRESS) SCRIPT:build/fp_job/program_job.tcl

openocd:
	$(OPENOCD) $(OPENOCD_CFG)

debug debug-lim:
	@$(MAKE) BOARD=$(BOARD) PROJ_CONF=$(PROJ_CONF) MEM_TARGET=lim-debug gdb-lim

debug-ddr:
	@$(MAKE) BOARD=$(BOARD) PROJ_CONF=$(PROJ_CONF) MEM_TARGET=ddr-debug gdb-ddr

gdb-lim: $(ELF_FILE)
	$(GDB) $(ELF_FILE) \
		-ex 'set $$target_riscv=1' \
		-ex 'set mem inaccessible-by-default off' \
		-ex 'target extended-remote localhost:3333' \
		-ex 'monitor reset halt' \
		-ex 'load' \
		-ex 'thread apply all set $$pc = _start' \
		-ex 'continue'

gdb-ddr: $(ELF_FILE)
	$(GDB) $(ELF_FILE) \
		-ex 'set pagination off' \
		-ex 'set $$target_riscv=1' \
		-ex 'set mem inaccessible-by-default off' \
		-ex 'target extended-remote localhost:3333' \
		-ex 'monitor halt' \
		-ex 'thread 2' \
		-ex 'load' \
		-ex 'thread apply 2-5 set $$pc = _start' \
		-ex 'continue'

clean:
	@rm -rf build .gdbinit
	@echo "=============================================="
	@echo "Build cleaned for board: $(BOARD) "
	@echo "=============================================="

help:
	@echo "========================================================================"
	@echo "                 PIC64GX Application - Makefile Help                   "
	@echo "========================================================================"
	@echo "Available Boards: $(AVAILABLE_BOARDS) (select via BOARD=<name>)"
	@echo ""
	@echo "1. Build Targets (make BOARD=<board> <target>):"
	@echo "   lim-debug        : Build for execution from L2-LIM (Debug mode, -Og)."
	@echo "   lim-release      : Build for execution from L2-LIM (Release mode, -O2)."
	@echo "   ddr-debug        : Build for execution from DDR (Debug mode, -Og)."
	@echo "   ddr-release      : Build for execution from DDR (Release mode, -O2)."
	@echo "   envm-lim         : Build for eNVM boot, running in L2-LIM (Release mode)."
	@echo ""
	@echo "2. JTAG Debugging:"
	@echo "   openocd          : Start OpenOCD connection to the board (Terminal 1)."
	@echo "   debug-lim        : Build lim-debug, reset/load via GDB, and run (Terminal 2)."
	@echo "   debug-ddr        : Build ddr-debug, halt/load via GDB without resetting DDR (Terminal 2)."
	@echo ""
	@echo "3. Flashing & Deployment:"
	@echo "   program-envm-lim : Build envm-lim and program into eNVM using Bootmode Programmer."
	@echo "   program-job      : Program the FPGA using the .job file specified in board.mk."
	@echo ""
	@echo "4. Utilities:"
	@echo "   memusage         : Show memory usage summary for the active target."
	@echo "   clean            : Remove all generated build files."
	@echo "========================================================================"