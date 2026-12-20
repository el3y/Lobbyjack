.DEFAULT_GOAL := all
ifndef PS5_PAYLOAD_SDK
$(error PS5_PAYLOAD_SDK isn't set, point it at your PS5 payload SDK)
endif

include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk

ELF := output/lanparty-ps5.elf
CFLAGS := -O2 -Wall -Werror -Iinclude -Ivendor/monocypher -Ivendor/ptrace
SRC := $(wildcard source/*.c) vendor/monocypher/monocypher.c vendor/ptrace/ptrace.c

.PHONY: all clean
all: $(ELF) output/lanparty-menu.elf

output/lanparty-menu.elf: menu/menu.c PS5.MK
	mkdir -p $(dir $@)
	$(CC) -O2 -Wall -Werror -o $@ menu/menu.c
	$(STRIP) $@

include/page.h: source/page.html page.sh
	./page.sh

$(ELF): $(SRC) $(wildcard include/*.h) include/page.h PS5.MK
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $(SRC) -lpthread -lSceNet -lSceNotification -lSceSystemService -lSceUserService -lSceSysmodule -lkernel
	$(STRIP) $@

clean:
	rm -f $(ELF) output/lanparty-menu.elf
