# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
CC      = arm-none-eabi-gcc
OBJDUMP = arm-none-eabi-objdump
ARCH    = -mcpu=cortex-m3 -mthumb
CFLAGS  = $(ARCH) -O2 -nostdlib -ffreestanding -fno-builtin -static -Wall -DMARKER_ADDR=0x2000FFF0u
LDFLAGS = -T link.ld -Wl,--gc-sections -Wl,--no-warn-rwx-segments

all: trm_tests.elf bench_m3.elf

trm_tests.elf: startup.S trm_tests.S link.ld
	$(CC) $(ARCH) -nostdlib -static $(LDFLAGS) startup.S trm_tests.S -o $@
	$(OBJDUMP) -d $@ > trm_tests.dis

bench_m3.elf: startup.S ../fw/bench.c link.ld
	$(CC) $(CFLAGS) $(LDFLAGS) startup.S ../fw/bench.c -o $@ -lgcc
	$(OBJDUMP) -d $@ > bench_m3.dis

clean:
	rm -f *.elf *.dis
