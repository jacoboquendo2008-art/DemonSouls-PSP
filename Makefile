TARGET = despspport
OBJS = src/main.o src/profile_ui.o src/ds_font.o src/stage_flow.o src/anim_rig.o src/world.o src/renderer_gu.o

CFLAGS = -O2 -G0 -Wall
ASFLAGS = $(CFLAGS)
LIBS = -lpsputility -lpspgum -lpspgu -lpspaudio -lm -lpsppower

BUILD_PRX = 1
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = despspport
PSP_LARGE_MEMORY = 1

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak