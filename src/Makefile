CROSS   ?= arm-none-eabi-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size

CPU     := -mcpu=cortex-m0plus -mthumb
CFLAGS  := $(CPU) -Os -g -Wall -Wextra -ffreestanding -fno-common \
           -ffunction-sections -fdata-sections \
           -fno-builtin-memset -fno-builtin-memcpy -fno-builtin-memmove
LDFLAGS := $(CPU) -T linker.ld -nostdlib -nostartfiles \
           -Wl,--gc-sections -Wl,-Map=alpha.map,--cref -Wl,--print-memory-usage
LIBS    := -lgcc

OBJS := startup.o hal.o libc.o lcd.o gfx.o keys.o led.o si4732.o bk4819.o bands.o radio.o \
        scan.o bandapp.o loot.o fc.o uart.o w25q.o battery.o memdump.o cmd.o settings.o menu.o channels.o main.o

all: alpha.elf alpha.bin alpha.hex alpha.flash.bin

alpha.elf: $(OBJS) linker.ld
	$(CC) $(OBJS) $(LDFLAGS) $(LIBS) -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

%.o: %.s
	$(CC) $(CFLAGS) -c -o $@ $<

alpha.bin: alpha.elf
	$(OBJCOPY) -O binary $< $@

alpha.hex: alpha.elf
	$(OBJCOPY) -O ihex $< $@

alpha.flash.bin: alpha.bin
	cp $< $@
	truncate -s 122880 $@

clean:
	rm -f $(OBJS) alpha.elf alpha.bin alpha.hex alpha.flash.bin alpha.map

.PHONY: all clean
