PSPSDK := $(shell psp-config --pspsdk-path)
TARGET   = ge_demo
OBJS     = src/main.o src/gfx.o src/scenes.o src/tex.o
BUILD_PRX = 0
PSP_EBOOT_TITLE = GE Demo

CFLAGS   = -O2 -G0 -Wall

CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS  = $(CFLAGS)

INCDIR   =
LIBDIR   =

LIBS = -lpspgum -lpspgu -lpsppower -lm

EXTRA_TARGETS = EBOOT.PBP

include $(PSPDEV)/psp/sdk/lib/build.mak