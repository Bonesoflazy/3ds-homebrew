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

APP_TITLE		:=	I Just Hit My Head
APP_DESCRIPTION	:=	Ouch.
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
# The moving banner (the stranger crossing the pier): settings for the workspace's tools/banner3d.py. Without the
# file, or without Python and tools/bin/pycgfx, the banner is the still BANNER_IMAGE. python.org's Python isn't on
# this shell's PATH, so it's looked for where its installer puts it too.
BANNER_3D	:=	meta/banner3d.txt
BANNER3D_PY	:=	$(CURDIR)/../../tools/banner3d.py
PYCGFX		:=	$(CURDIR)/../../tools/bin/pycgfx/main.py
# What the moving banner is made from: the settings, the pictures they name (back = / sprite = lines) and the tool.
BANNER3D_DEPS	:=	$(wildcard $(BANNER_3D) $(BANNER3D_PY) $(shell sed -n 's/^\(back\|sprite\)[ \t]*=[ \t]*\([^ \t\#]*\).*/\2/p' $(BANNER_3D) 2>/dev/null))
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

LIBS	:= -lcitro2d -lcitro3d -lvorbisidec -logg -lctru -lm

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
# World art: every PNG in gfx/textures/ (walls, floors) and gfx/objects/ (standing pictures) goes into one atlas, and
# its file name (without .png) is the name dream files use. textures.txt lists the names in atlas order so the game
# can look them up. Depending on the folders themselves catches added or deleted PNGs.
#---------------------------------------------------------------------------------
TEXTURE_DIRS	:=	$(GRAPHICS)/textures $(GRAPHICS)/objects
TEXTURE_PNGS	:=	$(sort $(wildcard $(GRAPHICS)/textures/*.png)) $(sort $(wildcard $(GRAPHICS)/objects/*.png))
TEXTURE_ATLAS	:=	$(GFXBUILD)/textures.t3x
# Each gfx/textures PNG also on its own, for tiles that scroll (a repeating picture can't live in the atlas).
SINGLE_T3X	:=	$(patsubst $(GRAPHICS)/textures/%.png,$(GFXBUILD)/single/%.t3x,$(wildcard $(GRAPHICS)/textures/*.png))
# The loading picture between dreams: a sprite sheet with its frames side by side (see source/loading.c). Packed as an
# atlas so it can be any size, not only powers of two.
LOADING_T3X	:=	$(GFXBUILD)/loading.t3x

#---------------------------------------------------------------------------------
all: $(BUILD) $(GFXBUILD) $(DEPSDIR) $(ROMFS_T3XFILES) $(T3XHFILES) $(TEXTURE_ATLAS) $(SINGLE_T3X) $(LOADING_T3X)
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

$(TEXTURE_ATLAS): $(TEXTURE_PNGS) $(TEXTURE_DIRS) | $(GFXBUILD)
	@echo textures: $(notdir $(TEXTURE_PNGS))
	@tex3ds --atlas -f rgba8888 -z auto -o $@ $(TEXTURE_PNGS)
	@printf '%s\n' $(basename $(notdir $(TEXTURE_PNGS))) > $(GFXBUILD)/textures.txt

$(LOADING_T3X): $(GRAPHICS)/loading.png | $(GFXBUILD)
	@echo loading picture: $(notdir $<)
	@tex3ds --atlas -f rgba8888 -z auto -o $@ $<

$(GFXBUILD)/single/%.t3x: $(GRAPHICS)/textures/%.png
	@mkdir -p $(GFXBUILD)/single
	@tex3ds -f rgba8888 -z auto -o $@ $<

#---------------------------------------------------------------------------------
# make cia: builds the .elf (and romfs graphics) first, then packages a .cia
#---------------------------------------------------------------------------------
# make cia (and make send) repack the .cia only when something in it changed: the program, the icon, the banner,
# the RSF, a RomFS file or this Makefile. A fresh make checks it, because only after "all" has run does the .elf
# carry its new date.
cia: all
	@if $(MAKE) -q --no-print-directory $(OUTPUT).cia; then echo "$(TARGET).cia is up to date"; \
	else $(MAKE) --no-print-directory $(OUTPUT).cia; fi

$(OUTPUT).cia: $(OUTPUT).elf $(RSF) $(ICON) $(BANNER_IMAGE) $(BANNER_AUDIO) $(ROMFS_DEPS) $(BANNER3D_DEPS) Makefile
	@if [ -f $(BANNER_3D) ] && [ -n "$(PYTHON)" ] && [ -f $(PYCGFX) ]; then \
		"$(PYTHON)" $(BANNER3D_PY) $(BANNER_3D) $(BUILD)/banner.cgfx --preview meta/banner_preview.gif || exit 1; \
		bannertool makebanner -ci $(BUILD)/banner.cgfx -a $(BANNER_AUDIO) -o $(BUILD)/banner.bnr || exit 1; \
		bannertool makesmdh -s "$(APP_TITLE)" -l "$(APP_DESCRIPTION)" -p "$(APP_AUTHOR)" -i $(ICON) \
			-f visible,allow3d,recordusage,extendedbanner -o $(BUILD)/icon.smdh || exit 1; \
	else \
		if [ -f $(BANNER_3D) ]; then echo "note: still banner (the moving one needs Python and tools/bin/pycgfx)"; fi; \
		bannertool makebanner -i $(BANNER_IMAGE) -a $(BANNER_AUDIO) -o $(BUILD)/banner.bnr || exit 1; \
		bannertool makesmdh -s "$(APP_TITLE)" -l "$(APP_DESCRIPTION)" -p "$(APP_AUTHOR)" -i $(ICON) \
			-o $(BUILD)/icon.smdh || exit 1; \
	fi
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
