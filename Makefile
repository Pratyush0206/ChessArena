CC = gcc
CFLAGS = -std=c11 -D_GNU_SOURCE -Wall -Wextra -g -pthread
SOURCES = src/main.c src/game.c src/referee.c src/bot.c src/stop.c src/sync.c src/queue.c \
          src/tournament.c
HEADERS = src/game.h src/referee.h src/bot.h src/stop.h src/sync.h src/queue.h \
          src/tournament.h

all: arena slow_bot cheater_bot

arena: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) -O2 -o arena $(SOURCES)

slow_bot: bots/slow_bot.c
	$(CC) $(CFLAGS) -O2 -o slow_bot bots/slow_bot.c

cheater_bot: bots/cheater_bot.c
	$(CC) $(CFLAGS) -O2 -o cheater_bot bots/cheater_bot.c

tsan: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) -fsanitize=thread -o arena-tsan $(SOURCES)

asan: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) -fsanitize=address,undefined -o arena-asan $(SOURCES)

clean:
	rm -f arena arena-tsan arena-asan slow_bot cheater_bot

.PHONY: all tsan asan clean
