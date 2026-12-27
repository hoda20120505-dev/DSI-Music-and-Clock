BLOCKSDS ?= /opt/blocksds/core
NAME := boot
GAME_TITLE := Clock Player
SOURCEDIRS := source mad
INCLUDEDIRS := source mad
DEFINES := -DFPM_64BIT -DNDEBUG
ARM7ELF := $(BLOCKSDS)/sys/arm7/main_core/arm7_dswifi_maxmod.elf
LIBS := -ldswifi9 -lmm9 -lnds9
LIBDIRS := $(BLOCKSDS)/libs/dswifi $(BLOCKSDS)/libs/maxmod $(BLOCKSDS)/libs/libnds
include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile
