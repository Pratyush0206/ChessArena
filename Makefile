CC      = gcc
CFLAGS  = -std=c11 -D_GNU_SOURCE -Wall -Wextra -O2 -g $(SAN)
LDFLAGS = -pthread $(SAN)

# The debug builds below override these, so each build keeps its own objects.
BUILD = build/normal
ARENA = arena
SAN   =

OBJS = $(patsubst src/%.c,$(BUILD)/%.o,$(wildcard src/*.c))

all: $(ARENA)

$(ARENA): $(OBJS)
	$(CC) -o $@ $^ $(LDFLAGS)

$(BUILD)/%.o: src/%.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -pthread -MMD -c -o $@ $<

# Debug builds: finds data races (tsan) and memory errors (asan).
tsan:
	$(MAKE) BUILD=build/tsan ARENA=arena-tsan SAN=-fsanitize=thread
asan:
	$(MAKE) BUILD=build/asan ARENA=arena-asan SAN=-fsanitize=address,undefined

clean:
	rm -rf build arena arena-tsan arena-asan

-include $(OBJS:.o=.d)

.PHONY: all tsan asan clean
