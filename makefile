# Atanua GNU makefile
#
# Windows (primary): w64devkit / MinGW-w64 GCC + SDL2 mingw dev package.
#   make -j8                         (or run build.bat)
#   make -j8 SDL2_DIR=path/to/SDL2-x.y.z/x86_64-w64-mingw32
#   make DEBUG=1                     (console subsystem, -g -O0)
# Linux (best effort): needs sdl2-config, GL and GLU development packages.
#   make -j8

ifeq ($(OS),Windows_NT)
  PLATFORM := windows
else
  PLATFORM := linux
endif

OUTDIR := out

ifeq ($(origin CC),default)
  CC := gcc
endif
ifeq ($(origin CXX),default)
  CXX := g++
endif

# --- sources: every .c/.cpp under src/, minus test/apple-only files -------
SRC_DIRS := src/8051 src/basecode src/chip src/core src/glee src/stb \
            src/tinyxml_2_5_3/tinyxml
EXCLUDE  := src/tinyxml_2_5_3/tinyxml/xmltest.cpp

CXX_SRC := $(filter-out $(EXCLUDE),$(foreach d,$(SRC_DIRS),$(wildcard $(d)/*.cpp)))
C_SRC   := $(foreach d,$(SRC_DIRS),$(wildcard $(d)/*.c))

OBJS := $(patsubst src/%.cpp,$(OUTDIR)/%.o,$(CXX_SRC)) \
        $(patsubst src/%.c,$(OUTDIR)/%.o,$(C_SRC))
DEPS := $(OBJS:.o=.d)

# --- flags ------------------------------------------------------------------
ifdef DEBUG
  OPT := -O0 -g
else
  OPT := -O2
endif

CPPFLAGS := -Isrc/include -Isrc -Isrc/tinyxml_2_5_3/tinyxml -MMD -MP
COMMON   := $(OPT) -fno-strict-aliasing -Wno-write-strings -Wno-narrowing
CFLAGS   := $(COMMON)
CXXFLAGS := $(COMMON) -fpermissive

ifeq ($(PLATFORM),windows)
  SDL2_DIR ?= ../atanua2-deps/SDL2-2.32.10/x86_64-w64-mingw32
  CPPFLAGS += -I$(SDL2_DIR)/include/SDL2 -I$(SDL2_DIR)/include -D_CRT_SECURE_NO_WARNINGS
  LDFLAGS  := -L$(SDL2_DIR)/lib -static-libgcc -static-libstdc++
  ifndef DEBUG
    LDFLAGS += -mwindows
  else
    LDFLAGS += -mconsole
  endif
  LIBS     := -lmingw32 -lSDL2main -lSDL2 -lopengl32 -lglu32 -lcomdlg32 \
              -lgdi32 -luser32 -lshell32 -lwinmm -lole32
  WINDRES  ?= windres
  RES_OBJ  := $(OUTDIR)/atanua_res.o
  TARGET   := atanua.exe
  SDL2_DLL := SDL2.dll
else
  SDL2_CONFIG ?= sdl2-config
  CPPFLAGS += $(shell $(SDL2_CONFIG) --cflags)
  LDFLAGS  :=
  LIBS     := $(shell $(SDL2_CONFIG) --libs) -lGL -lGLU -ldl -lpthread
  RES_OBJ  :=
  TARGET   := atanua
  SDL2_DLL :=
endif

# --- rules ------------------------------------------------------------------
.PHONY: all clean
all: $(TARGET) $(SDL2_DLL)

$(TARGET): $(OBJS) $(RES_OBJ)
	$(CXX) $(LDFLAGS) -o $@ $^ $(LIBS)

$(OUTDIR)/%.o: src/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

$(OUTDIR)/%.o: src/%.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(OUTDIR)/atanua_res.o: atanua.rc icon1.ico src/include/resource.h
	@mkdir -p $(@D)
	$(WINDRES) -Isrc/include -O coff $< -o $@

SDL2.dll: $(SDL2_DIR)/bin/SDL2.dll
	cp $< $@

clean:
	rm -rf $(OUTDIR) $(TARGET) $(SDL2_DLL)

-include $(DEPS)
