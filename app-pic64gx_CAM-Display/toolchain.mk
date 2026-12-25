# ==============================================================================
# Host OS, Microchip Tool Paths & RISC-V Cross-Compiler Configuration
# ==============================================================================

ifeq ($(OS), Windows_NT)
  $(info INFO: Windows detected)
  HOST_OS      := Windows
  HOST_WINDOWS := true
  BIN_EXT      := .exe
  PYTHON       ?= python.exe
  MPFS_BOOTMODE_PROGRAMMER = $(SC_INSTALL_DIR)\eclipse\jre\bin\java.exe -jar $(SC_INSTALL_DIR)\extras\mpfs\mpfsBootmodeProgrammer.jar
  MPFS_BOOTMODE_PROGRAMMER := $(subst \,/,$(MPFS_BOOTMODE_PROGRAMMER))
  export SC_INSTALL_DIR := $(subst \,/,$(SC_INSTALL_DIR))
else
  SYSTEM := $(shell uname -s)
  ifneq (, $(findstring Linux, $(SYSTEM)))
    export PATH := /usr/bin:$(PATH)
    $(info INFO: Linux detected)
    HOST_OS    := Linux
    HOST_LINUX := true
    BIN_EXT    :=
    PYTHON     ?= python3
    ifneq ($(origin XDG_SESSION_DESKTOP),undefined)
      HOST_LINUX_DESKTOP := true
      $(info INFO: Linux Desktop detected)
    endif
  else
    $(error Unsupported build platform $(SYSTEM))
  endif
endif

CROSS_COMPILE ?= riscv-none-elf-

CC      := $(CROSS_COMPILE)gcc
AS      := $(CROSS_COMPILE)gcc
LD      := $(CROSS_COMPILE)gcc
OBJCOPY := $(CROSS_COMPILE)objcopy
OBJDUMP := $(CROSS_COMPILE)objdump
READELF := $(CROSS_COMPILE)readelf
SIZE    := $(CROSS_COMPILE)size
GDB     := $(CROSS_COMPILE)gdb

# Host utilities & flash programmers
CRCFBIGEN      ?= $(PYTHON) tools/crcfbigen.py
MPFS_TERMINAL  ?= $(PYTHON) tools/mpfs-terminal.py
MEMUSAGE       ?= $(PYTHON) tools/memusage.py
SOC_GEN_SCRIPT := platform/soc_config_generator/mpfs_configuration_generator.py

ifeq ($(HOST_OS),Windows)
    HSS_PAYLOAD_GEN_DIR := tools/hss-payload-generator/binaries
    HSS_PAYLOAD_GEN     := $(HSS_PAYLOAD_GEN_DIR)/hss-payload-generator.exe
else
    HSS_PAYLOAD_GEN_DIR ?= tools/hss-payload-generator
    ifeq ($(wildcard $(HSS_PAYLOAD_GEN_DIR)/Makefile),)
        HSS_PAYLOAD_GEN_DIR := tools
    endif
    HSS_PAYLOAD_GEN     := $(HSS_PAYLOAD_GEN_DIR)/hss-payload-generator$(BIN_EXT)
endif

export SC_INSTALL_DIR FPGENPROG FPEXPRESS BOOTMODE_PROGRAMMER