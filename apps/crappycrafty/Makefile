#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITARM)),)
$(error "Please set DEVKITARM in your environment. export DEVKITARM=<path to>devkitARM")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITARM)/3ds_rules

#---------------------------------------------------------------------------------
# TARGET is the name of the output
# BUILD is the directory where object files & intermediate files will be placed
# SOURCES is a list of directories containing source code
# DATA is a list of directories containing data files
# INCLUDES is a list of directories containing header files
# GRAPHICS is a list of directories containing graphics files
# GFXBUILD is the directory where converted graphics files will be placed
#   If set to $(BUILD), it will statically link in the converted
#   files as if they were data files.
#
# NO_SMDH: if set to anything, no SMDH file is generated.
# ROMFS is the directory which contains the RomFS, relative to the Makefile (Optional)
# APP_TITLE is the name of the app stored in the SMDH file (Optional)
# APP_DESCRIPTION is the description of the app stored in the SMDH file (Optional)
# APP_AUTHOR is the author of the app stored in the SMDH file (Optional)
# ICON is the filename of the icon (.png), relative to the project folder.
#   If not set, it attempts to use one of the following (in this order):
#     - <Project name>.png
#     - icon.png
#     - <libctru folder>/default_icon.png
#---------------------------------------------------------------------------------
TARGET		:=	$(notdir $(CURDIR))
BUILD		:=	build
SOURCES		:=	source ../../shared
DATA		:=	data
INCLUDES	:=	include ../../shared
GRAPHICS	:=	gfx
#GFXBUILD	:=	$(BUILD)
ROMFS		:=	romfs
GFXBUILD	:=	$(ROMFS)/gfx

APP_TITLE		:=	Crappy Crafty
APP_DESCRIPTION	:=	Dig, build, survive the night.
APP_AUTHOR		:=	Noelle
ICON			:=	meta/icon.png

# CIA packaging inputs (see CLAUDE.md)
RSF			:=	meta/app.rsf
BANNER_IMAGE	:=	meta/banner.png
BANNER_AUDIO	:=	meta/banner.wav
# make send: build the .cia and send it to a 3DS running CIA Receiver (apps/receiver), which installs it; then start
# the game from the HOME Menu. make send IP=192.168.1.20 skips looking for the 3DS. Uses the workspace's
# tools/send_cia.py (Python).
SEND_CIA	:=	$(CURDIR)/../../tools/send_cia.py
# python.org's Python isn't on this shell's PATH, so it's looked for where its installer puts it too.
PYTHON		?=	$(firstword $(shell command -v python3 2>/dev/null) $(wildcard /c/Users/$(USER)/AppData/Local/Programs/Python/Python3*/python.exe))

#---------------------------------------------------------------------------------
# options for code generation
#---------------------------------------------------------------------------------
ARCH	:=	-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft

CFLAGS	:=	-g -Wall -O2 -mword-relocations \
			-ffunction-sections \
			$(ARCH)

CFLAGS	+=	$(INCLUDE) -D__3DS__

CXXFLAGS	:= $(CFLAGS) -fno-rtti -fno-exceptions -std=gnu++11

ASFLAGS	:=	-g $(ARCH)
LDFLAGS	=	-specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)

LIBS	:= -lcitro2d -lcitro3d -lvorbisidec -logg -lmpg123 -lctru -lm

#---------------------------------------------------------------------------------
# list of directories containing libraries, this must be the top level containing
# include and lib
#---------------------------------------------------------------------------------
LIBDIRS	:= $(PORTLIBS) $(CTRULIB)


#---------------------------------------------------------------------------------
# no real need to edit anything past this point unless you need to add additional
# rules for different file extensions
#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)

export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
			$(foreach dir,$(GRAPHICS),$(CURDIR)/$(dir)) \
			$(foreach dir,$(DATA),$(CURDIR)/$(dir))

export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
PICAFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.v.pica)))
SHLISTFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.shlist)))
GFXFILES	:=	$(foreach dir,$(GRAPHICS),$(notdir $(wildcard $(dir)/*.t3s)))
BINFILES	:=	$(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

#---------------------------------------------------------------------------------
# use CXX for linking C++ projects, CC for standard C
#---------------------------------------------------------------------------------
ifeq ($(strip $(CPPFILES)),)
#---------------------------------------------------------------------------------
	export LD	:=	$(CC)
#---------------------------------------------------------------------------------
else
#---------------------------------------------------------------------------------
	export LD	:=	$(CXX)
#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------

#---------------------------------------------------------------------------------
ifeq ($(GFXBUILD),$(BUILD))
#---------------------------------------------------------------------------------
export T3XFILES :=  $(GFXFILES:.t3s=.t3x)
#---------------------------------------------------------------------------------
else
#---------------------------------------------------------------------------------
export ROMFS_T3XFILES	:=	$(patsubst %.t3s, $(GFXBUILD)/%.t3x, $(GFXFILES))
export T3XHFILES		:=	$(patsubst %.t3s, $(BUILD)/%.h, $(GFXFILES))
#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------

export OFILES_SOURCES 	:=	$(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)

export OFILES_BIN	:=	$(addsuffix .o,$(BINFILES)) \
			$(PICAFILES:.v.pica=.shbin.o) $(SHLISTFILES:.shlist=.shbin.o) \
			$(addsuffix .o,$(T3XFILES))

export OFILES := $(OFILES_BIN) $(OFILES_SOURCES)

export HFILES	:=	$(PICAFILES:.v.pica=_shbin.h) $(SHLISTFILES:.shlist=_shbin.h) \
			$(addsuffix .h,$(subst .,_,$(BINFILES))) \
			$(GFXFILES:.t3s=.h)

export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			-I$(CURDIR)/$(BUILD)

export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

export _3DSXDEPS	:=	$(if $(NO_SMDH),,$(OUTPUT).smdh)

# The .3dsx carries the RomFS inside it, but the template only rebuilds it when the code changes: without this, an
# edited dream file (or any romfs/ file) silently ships stale in the .3dsx. (make cia always repacks, so the .cia was fine.)
export ROMFS_DEPS	:=	$(if $(ROMFS),$(shell find $(CURDIR)/$(ROMFS) -type f 2>/dev/null))

ifeq ($(strip $(ICON)),)
	icons := $(wildcard *.png)
	ifneq (,$(findstring $(TARGET).png,$(icons)))
		export APP_ICON := $(TOPDIR)/$(TARGET).png
	else
		ifneq (,$(findstring icon.png,$(icons)))
			export APP_ICON := $(TOPDIR)/icon.png
		endif
	endif
else
	export APP_ICON := $(TOPDIR)/$(ICON)
endif

ifeq ($(strip $(NO_SMDH)),)
	export _3DSXFLAGS += --smdh=$(CURDIR)/$(TARGET).smdh
endif

ifneq ($(ROMFS),)
	export _3DSXFLAGS += --romfs=$(CURDIR)/$(ROMFS)
endif

.PHONY: all clean cia send

#---------------------------------------------------------------------------------
# Art: every PNG in gfx/blocks/ (16x16 block faces) and gfx/items/ (item pictures) goes into romfs/gfx/blocks.t3x (one
# atlas, so dropped items draw with the world shader) and every PNG in gfx/ui/ (the HUD)
# into romfs/gfx/ui.t3x. Each atlas gets a .txt beside it listing the file names (without .png) in atlas order: the
# game finds a picture by name (romfs/blocks.txt names them). Depending on the folders catches added or deleted PNGs.
#---------------------------------------------------------------------------------
BLOCK_PNGS	:=	$(sort $(wildcard $(GRAPHICS)/blocks/*.png)) $(sort $(wildcard $(GRAPHICS)/items/*.png))
UI_PNGS		:=	$(sort $(wildcard $(GRAPHICS)/ui/*.png))
ATLASES		:=	$(GFXBUILD)/blocks.t3x $(GFXBUILD)/ui.t3x

#---------------------------------------------------------------------------------
all: $(BUILD) $(GFXBUILD) $(DEPSDIR) $(ROMFS_T3XFILES) $(T3XHFILES) $(ATLASES)
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

$(GFXBUILD)/blocks.t3x: $(BLOCK_PNGS) $(GRAPHICS)/blocks $(GRAPHICS)/items | $(GFXBUILD)
	@echo blocks: $(words $(BLOCK_PNGS)) pictures
	@tex3ds --atlas -f rgba8888 -z auto -o $@ $(BLOCK_PNGS)
	@printf '%s\n' $(basename $(notdir $(BLOCK_PNGS))) > $(GFXBUILD)/blocks.txt

$(GFXBUILD)/ui.t3x: $(UI_PNGS) $(GRAPHICS)/ui | $(GFXBUILD)
	@echo ui: $(words $(UI_PNGS)) pictures
	@tex3ds --atlas -f rgba8888 -z auto -o $@ $(UI_PNGS)
	@printf '%s\n' $(basename $(notdir $(UI_PNGS))) > $(GFXBUILD)/ui.txt

#---------------------------------------------------------------------------------
# make cia: builds the .elf (and romfs graphics) first, then packages a .cia
#---------------------------------------------------------------------------------
# make cia (and make send) repack the .cia only when something in it changed: the program, the icon, the banner,
# the RSF, a RomFS file or this Makefile. A fresh make checks it, because only after "all" has run does the .elf
# carry its new date.
cia: all
	@if $(MAKE) -q --no-print-directory $(OUTPUT).cia; then echo "$(TARGET).cia is up to date"; \
	else $(MAKE) --no-print-directory $(OUTPUT).cia; fi

$(OUTPUT).cia: $(OUTPUT).elf $(RSF) $(ICON) $(BANNER_IMAGE) $(BANNER_AUDIO) $(ROMFS_DEPS) Makefile
	@bannertool makebanner -i $(BANNER_IMAGE) -a $(BANNER_AUDIO) -o $(BUILD)/banner.bnr
	@bannertool makesmdh -s "$(APP_TITLE)" -l "$(APP_DESCRIPTION)" -p "$(APP_AUTHOR)" -i $(ICON) -o $(BUILD)/icon.smdh
	@makerom -f cia -o $(OUTPUT).cia -target t -exefslogo -elf $(OUTPUT).elf -rsf $(RSF) \
		-icon $(BUILD)/icon.smdh -banner $(BUILD)/banner.bnr
	@echo built ... $(TARGET).cia

send: cia
	@if [ -z "$(PYTHON)" ]; then echo "make send needs Python (see the workspace CLAUDE.md)"; exit 1; fi
	@"$(PYTHON)" -I $(SEND_CIA) $(if $(IP),--ip $(IP)) $(OUTPUT).cia

$(BUILD):
	@mkdir -p $@

ifneq ($(GFXBUILD),$(BUILD))
$(GFXBUILD):
	@mkdir -p $@
endif

ifneq ($(DEPSDIR),$(BUILD))
$(DEPSDIR):
	@mkdir -p $@
endif

#---------------------------------------------------------------------------------
clean:
	@echo clean ...
	@rm -fr $(BUILD) $(TARGET).3dsx $(OUTPUT).smdh $(TARGET).elf $(TARGET).cia $(GFXBUILD)

#---------------------------------------------------------------------------------
$(GFXBUILD)/%.t3x	$(BUILD)/%.h	:	%.t3s
#---------------------------------------------------------------------------------
	@echo $(notdir $<)
	@tex3ds -i $< -H $(BUILD)/$*.h -d $(DEPSDIR)/$*.d -o $(GFXBUILD)/$*.t3x

# The template only rebuilds a .t3x when its .t3s changes; also rebuild when any source image changes.
$(ROMFS_T3XFILES): $(wildcard $(GRAPHICS)/*.png)

#---------------------------------------------------------------------------------
else

#---------------------------------------------------------------------------------
# main targets
#---------------------------------------------------------------------------------
$(OUTPUT).3dsx	:	$(OUTPUT).elf $(_3DSXDEPS) $(ROMFS_DEPS)

$(OFILES_SOURCES) : $(HFILES)

$(OUTPUT).elf	:	$(OFILES)

#---------------------------------------------------------------------------------
# you need a rule like this for each extension you use as binary data
#---------------------------------------------------------------------------------
%.bin.o	%_bin.h :	%.bin
#---------------------------------------------------------------------------------
	@echo $(notdir $<)
	@$(bin2o)

#---------------------------------------------------------------------------------
.PRECIOUS	:	%.t3x %.shbin
#---------------------------------------------------------------------------------
%.t3x.o	%_t3x.h :	%.t3x
#---------------------------------------------------------------------------------
	$(SILENTMSG) $(notdir $<)
	$(bin2o)

#---------------------------------------------------------------------------------
%.shbin.o %_shbin.h : %.shbin
#---------------------------------------------------------------------------------
	$(SILENTMSG) $(notdir $<)
	$(bin2o)

-include $(DEPSDIR)/*.d

#---------------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------------
