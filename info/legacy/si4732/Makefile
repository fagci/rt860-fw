CROSS   ?= arm-none-eabi-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size

CPU     := -mcpu=cortex-m0plus -mthumb
CFLAGS  := $(CPU) -Os -g -Wall -Wextra -ffreestanding -fno-common \
           -ffunction-sections -fdata-sections
LDFLAGS := $(CPU) -T linker.ld -nostdlib -nostartfiles \
           -Wl,--gc-sections -Wl,-Map=si4732.map,--cref -Wl,--print-memory-usage

OBJS := startup.o main.o

all: si4732.elf si4732.bin si4732.hex si4732.flash.bin

si4732.elf: $(OBJS) linker.ld
	$(CC) $(LDFLAGS) -o $@ $(OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

si4732.bin: si4732.elf
	$(OBJCOPY) -O binary $< $@

si4732.hex: si4732.elf
	$(OBJCOPY) -O ihex $< $@

si4732.flash.bin: si4732.bin
	cp $< $@
	truncate -s 122880 $@

clean:
	rm -f $(OBJS) si4732.elf si4732.bin si4732.hex si4732.flash.bin si4732.map

.PHONY: all clean
