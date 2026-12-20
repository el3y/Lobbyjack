.DEFAULT_GOAL := all
ifndef PS4_PAYLOAD_SDK
$(error PS4_PAYLOAD_SDK isn't set, point it at your PS4 payload SDK)
endif

include $(PS4_PAYLOAD_SDK)/toolchain/orbis.mk

ELF := output/lanparty-ps4.elf
CFLAGS := -O2 -Wall -Werror -Iinclude -Ivendor/monocypher
SRC := $(wildcard source/*.c) vendor/monocypher/monocypher.c

.PHONY: all clean
all: $(ELF)

include/page.h: source/page.html page.sh
	./page.sh

$(ELF): $(SRC) $(wildcard include/*.h) include/page.h PS4.MK
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $(SRC) -lpthread -lSceNet -lSceSystemService -lSceUserService -lSceSysmodule -lkernel
	$(STRIP) $@

clean:
	rm -f $(ELF)
