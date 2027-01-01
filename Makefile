TARGET = despspport
OBJS = src/main.o src/des_engine.o

CFLAGS = -O2 -G0 -Wall -Wextra
ASFLAGS = $(CFLAGS)
LIBS = -lpspgum -lpspgu -lm

BUILD_PRX = 1
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = despspport

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
