CC		:= cc
CFLAGS	:= -O2 -std=c23 \
		   -Wall -Wextra -Wshadow -Wstrict-prototypes -Wmissing-prototypes -Wundef -Wswitch \
		   -ffunction-sections -fdata-sections

CFLAGS += $(shell pkg-config --cflags sdl3)

LDFLAGS := -Wl,--gc-sections

LIBS := $(shell pkg-config --libs sdl3)

SRC      := $(wildcard src/*.c)
OBJ      := $(SRC:src/%.c=build/%.o)
DEP      := $(OBJ:.o=.d)

.PHONY: all clean

all: nes

nes: $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)

build/%.o: src/%.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

-include $(DEP)

clean:
	@rm -rf build nes
