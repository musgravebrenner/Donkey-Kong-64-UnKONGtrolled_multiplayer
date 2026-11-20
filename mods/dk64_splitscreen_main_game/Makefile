TARGET = mod.elf

CC ?= clang
LD ?= ld.lld

CFLAGS   := -D_LANGUAGE_C -target mips -mips2 -mabi=32 -O2 -G0 -mno-abicalls -DF3DEX_GBI_2 -mno-odd-spreg -mno-check-zero-division \
			-fomit-frame-pointer -ffast-math -fno-unsafe-math-optimizations -fno-builtin-memset -fno-builtin \
			-Wall -Wextra -Wno-incompatible-library-redeclaration -Wno-unused-parameter -Wno-unknown-pragmas -Wno-unused-variable -Wno-missing-braces -Wno-unsupported-floating-point-opt
CPPFLAGS := -DF3DEX_GBI_2x -nostdinc -D_LANGUAGE_C -DMIPS \
			-I include_shim \
			-I ../../lib/dk64_decomp/include \
			-I ../../lib/dk64_decomp/include/2.0L/PR \
			-I ../../lib/dk64_decomp/include/2.0L \
			-I ../../lib/dk64_decomp/include/libc \
			-I ../../lib/dk64_decomp/src
LDFLAGS  := -nostdlib -T mod.ld -Map build/mod.map --unresolved-symbols=ignore-all --emit-relocs -e 0 --no-nmagic

C_SRCS := $(wildcard src/*.c)
C_OBJS := $(C_SRCS:src/%.c=build/%.o)
C_DEPS := $(C_OBJS:.o=.d)

all: build/$(TARGET)

build/$(TARGET): $(C_OBJS) mod.ld | build
	$(LD) $(C_OBJS) $(LDFLAGS) -o build/$(TARGET)

build/%.o: src/%.c | build
	$(CC) $(CFLAGS) $(CPPFLAGS) $< -MMD -MF $(@:.o=.d) -c -o $@

build:
	mkdir -p build

clean:
	rm -rf build

.PHONY: all clean

-include $(C_DEPS)
