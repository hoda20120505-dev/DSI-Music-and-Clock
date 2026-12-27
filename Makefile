BLOCKSDS ?= /opt/blocksds/core
NAME := boot
GAME_TITLE := Clock Player
SOURCEDIRS := source mad
INCLUDEDIRS := source mad
DEFINES := -DFPM_64BIT -DNDEBUG
LIBS := -lmm9 -lnds9
LIBDIRS := $(BLOCKSDS)/libs/maxmod $(BLOCKSDS)/libs/libnds
include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile
