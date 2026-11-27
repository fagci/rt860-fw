CROSS   ?= arm-none-eabi-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size

CPU     := -mcpu=cortex-m0plus -mthumb
CFLAGS  := $(CPU) -Os -g -Wall -Wextra -ffreestanding -fno-common \
           -ffunction-sections -fdata-sections
LDFLAGS := $(CPU) -T linker.ld -nostdlib -nostartfiles \
           -Wl,--gc-sections -Wl,-Map=bk4819.map,--cref -Wl,--print-memory-usage

OBJS := startup.o main.o

all: bk4819.elf bk4819.bin bk4819.hex bk4819.flash.bin

bk4819.elf: $(OBJS) linker.ld
	$(CC) $(LDFLAGS) -o $@ $(OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

bk4819.bin: bk4819.elf
	$(OBJCOPY) -O binary $< $@

bk4819.hex: bk4819.elf
	$(OBJCOPY) -O ihex $< $@

bk4819.flash.bin: bk4819.bin
	cp $< $@
	truncate -s 122880 $@

clean:
	rm -f $(OBJS) bk4819.elf bk4819.bin bk4819.hex bk4819.flash.bin bk4819.map

.PHONY: all clean
