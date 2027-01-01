CC = gcc
CFLAGS = -std=c11 -D_GNU_SOURCE -Wall -Wextra -g -pthread
SOURCES = src/main.c src/game.c src/referee.c src/bot.c
HEADERS = src/game.h src/referee.h src/bot.h

all: arena

arena: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) -O2 -o arena $(SOURCES)

tsan: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) -fsanitize=thread -o arena-tsan $(SOURCES)

asan: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) -fsanitize=address,undefined -o arena-asan $(SOURCES)

clean:
	rm -f arena arena-tsan arena-asan

.PHONY: all tsan asan clean
