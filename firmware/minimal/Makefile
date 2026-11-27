CROSS   ?= arm-none-eabi-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size

CPU     := -mcpu=cortex-m0plus -mthumb
CFLAGS  := $(CPU) -Os -g -Wall -Wextra -ffreestanding -fno-common \
           -ffunction-sections -fdata-sections
LDFLAGS := $(CPU) -T linker.ld -nostdlib -nostartfiles \
           -Wl,--gc-sections -Wl,-Map=blink.map,--cref -Wl,--print-memory-usage

OBJS := startup.o main.o

all: blink.elf blink.bin blink.hex blink.flash.bin

blink.elf: $(OBJS) linker.ld
	$(CC) $(LDFLAGS) -o $@ $(OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

blink.bin: blink.elf
	$(OBJCOPY) -O binary $< $@

blink.hex: blink.elf
	$(OBJCOPY) -O ihex $< $@

blink.flash.bin: blink.bin
	cp $< $@
	truncate -s 122880 $@

clean:
	rm -f $(OBJS) blink.elf blink.bin blink.hex blink.flash.bin blink.map

.PHONY: all clean
