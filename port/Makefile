# Compila el núcleo de VirtuaRacingDeluxeEnhanced (PicoDrive + HLE, de PokaMilkTea) y nuestro front end (port/) para
# el SH-4 con la KallistiOS del port. Lo llama build_vr.sh con VRDE=<clon parcheado>, ZLIB=<fuentes de zlib> y el
# environ.sh de KOS cargado. Salida: $(BUILD)/vr.elf y $(BUILD)/1ST_READ.BIN.

VRDE  ?= $(error falta VRDE)
ZLIB  ?= $(error falta ZLIB)
BUILD ?= build
HERE  := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
PICO  := $(VRDE)/third_party/picodrive

CC      := $(KOS_CC_BASE)/bin/$(KOS_CC_PREFIX)-gcc
OBJCOPY := $(KOS_CC_BASE)/bin/$(KOS_CC_PREFIX)-objcopy

# La lista de PokaMilkTea (su Makefile), sin el Mega CD, la Pico, el SVP ni lo demás que el 32X no usa no se puede
# quitar sin tocar el núcleo: se deja igual.
CORE_SOURCES := $(addprefix $(PICO)/, \
	pico/pico.c pico/cart.c pico/memory.c pico/state.c pico/sek.c pico/z80if.c \
	pico/videoport.c pico/draw2.c pico/draw.c pico/mode4.c pico/misc.c pico/eeprom.c \
	pico/patch.c pico/debug.c pico/media.c pico/sms.c \
	pico/cd/mcd.c pico/cd/memory.c pico/cd/sek.c pico/cd/cdc.c pico/cd/cdd.c \
	pico/cd/cd_image.c pico/cd/cd_parse.c pico/cd/gfx.c pico/cd/gfx_dma.c pico/cd/misc.c \
	pico/cd/pcm.c pico/cd/megasd.c \
	pico/32x/32x.c pico/32x/memory.c pico/32x/draw.c pico/32x/sh2soc.c pico/32x/pwm.c \
	pico/pico/pico.c pico/pico/memory.c pico/pico/xpcm.c \
	pico/carthw/carthw.c pico/carthw/eeprom_spi.c \
	pico/carthw/svp/svp.c pico/carthw/svp/memory.c pico/carthw/svp/ssp16.c \
	pico/sound/sound.c pico/sound/resampler.c pico/sound/sn76496.c pico/sound/ym2612.c \
	pico/sound/ym2413.c pico/sound/vgm.c pico/sound/mix.c \
	cpu/fame/famec.c cpu/cz80/cz80.c cpu/drc/cmn.c cpu/sh2/sh2.c cpu/sh2/mame/sh2pico.c \
	unzip/unzip.c)
# VR_DRC (1 por defecto): el recompilador de SH-2 de PicoDrive con el backend de SH-4 (cpu/drc/emit_sh4.c, en
# vrde-naomi.patch); VR_DRC=0, solo el intérprete. Al cambiarlo, borrar $(BUILD): cambia la estructura SH2.
VR_DRC ?= 1
ifeq ($(VR_DRC),1)
CORE_SOURCES += $(PICO)/cpu/sh2/compiler.c
DRC_DEFINES := -DDRC_SH2
endif
VRDE_SOURCES := $(addprefix $(VRDE)/src/, core.c m68kpatch.c analog.c hle.c hud.c)
ZLIB_SOURCES := $(addprefix $(ZLIB)/, adler32.c crc32.c inflate.c inffast.c inftrees.c zutil.c deflate.c trees.c \
	compress.c uncompr.c gzlib.c gzread.c gzwrite.c gzclose.c infback.c)
PORT_SOURCES := $(HERE)main.c

OBJS := $(patsubst $(VRDE)/%.c,$(BUILD)/vrde/%.o,$(CORE_SOURCES) $(VRDE_SOURCES)) \
	$(patsubst $(ZLIB)/%.c,$(BUILD)/zlib/%.o,$(ZLIB_SOURCES)) \
	$(BUILD)/port/main.o

# HLE_INTEGER_ONLY: el HLE no calcula los vértices exactos (solo dibujamos los enteros del SH-2)
DEFINES := -DEMU_F68K -D_USE_CZ80 -DEL_LOGMASK=EL_STATUS -DNAOMI_HOST -DHLE_INTEGER_ONLY $(DRC_DEFINES)
INC     := -I$(PICO) -I$(VRDE)/src -I$(ZLIB)
# -O2 de KOS_CFLAGS; el núcleo tiene avisos que no son nuestros
# -MMD -MP: cada objeto apunta las cabeceras que incluye ($(BUILD)/**/*.d), y cambiar una lo recompila
CORE_CFLAGS := $(KOS_CFLAGS) $(DEFINES) $(INC) -Wno-unused -fno-strict-aliasing -w -MMD -MP
PORT_CFLAGS := $(KOS_CFLAGS) $(DEFINES) $(INC) -Wall -Wno-unused $(VR_CFLAGS) -MMD -MP

all: $(BUILD)/1ST_READ.BIN

$(BUILD)/vrde/%.o: $(VRDE)/%.c
	@mkdir -p $(dir $@)
	@$(CC) $(CORE_CFLAGS) -c $< -o $@ || { echo "FALLA $<"; false; }

$(BUILD)/zlib/%.o: $(ZLIB)/%.c
	@mkdir -p $(dir $@)
	@$(CC) $(KOS_CFLAGS) -w -c $< -o $@

$(BUILD)/port/main.o: $(HERE)main.c FORCE
	@mkdir -p $(dir $@)
	$(CC) $(PORT_CFLAGS) -c $< -o $@

$(BUILD)/vr.elf: $(OBJS)
	$(CC) $(KOS_LDFLAGS) -o $@ $(KOS_START) $(OBJS) $(KOS_LIBS) -lm 2> $(BUILD)/link.log || \
	  { grep -m40 "undefined reference\|error" $(BUILD)/link.log | sed 's/.*undefined reference to/  falta/' | sort -u; false; }

FORCE:
.PHONY: FORCE

-include $(OBJS:.o=.d)

$(BUILD)/1ST_READ.BIN: $(BUILD)/vr.elf
	$(OBJCOPY) -O binary -R .stack $< $@
	@ls -la $@
