CROSS   ?= arm-none-eabi-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size

CPU     := -mcpu=cortex-m0plus -mthumb
CFLAGS  := $(CPU) -Os -g -Wall -Wextra -ffreestanding -fno-common \
           -ffunction-sections -fdata-sections
LDFLAGS := $(CPU) -T linker.ld -nostdlib -nostartfiles \
           -Wl,--gc-sections -Wl,-Map=display.map,--cref -Wl,--print-memory-usage

OBJS := startup.o main.o

all: display.elf display.bin display.hex display.flash.bin

display.elf: $(OBJS) linker.ld
	$(CC) $(LDFLAGS) -o $@ $(OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

display.bin: display.elf
	$(OBJCOPY) -O binary $< $@

display.hex: display.elf
	$(OBJCOPY) -O ihex $< $@

display.flash.bin: display.bin
	cp $< $@
	truncate -s 122880 $@

clean:
	rm -f $(OBJS) display.elf display.bin display.hex display.flash.bin display.map

.PHONY: all clean
