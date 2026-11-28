CROSS   ?= arm-none-eabi-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size

CPU     := -mcpu=cortex-m0plus -mthumb
CFLAGS  := $(CPU) -Os -g -Wall -Wextra -ffreestanding -fno-common \
           -ffunction-sections -fdata-sections
LDFLAGS := $(CPU) -T linker.ld -nostdlib -nostartfiles \
           -Wl,--gc-sections -Wl,-Map=keyboard.map,--cref -Wl,--print-memory-usage

OBJS := startup.o main.o

all: keyboard.elf keyboard.bin keyboard.hex keyboard.flash.bin

keyboard.elf: $(OBJS) linker.ld
	$(CC) $(LDFLAGS) -o $@ $(OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

keyboard.bin: keyboard.elf
	$(OBJCOPY) -O binary $< $@

keyboard.hex: keyboard.elf
	$(OBJCOPY) -O ihex $< $@

keyboard.flash.bin: keyboard.bin
	cp $< $@
	truncate -s 122880 $@

clean:
	rm -f $(OBJS) keyboard.elf keyboard.bin keyboard.hex keyboard.flash.bin keyboard.map

.PHONY: all clean
