/* A bot: a child process that speaks UCI over two pipes. */
#ifndef BOT_H
#define BOT_H

#include <stddef.h>
#include <sys/types.h>

#define LINE_MAX_LEN 8192   /* longest line we accept from a bot */

typedef struct {
    const char *name;
    pid_t pid;
    int to_bot;             /* we write commands here (the bot's stdin) */
    int from_bot;           /* we read replies here (the bot's stdout) */
    char buf[LINE_MAX_LEN]; /* bytes read but not yet returned as lines */
    size_t len;
} Bot;

/* All functions return 0 on success and -1 on failure. */

/* Start the program at `path` with its memory capped at `mem_mb`. */
int bot_start(Bot *bot, const char *name, const char *path, long mem_mb);

/* Do the UCI startup. A `skill` of -1 leaves the strength at its default. */
int bot_init_uci(Bot *bot, int skill);

/* Send one command, formatted like printf. The newline is added here. */
int bot_send(Bot *bot, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

/* Read one line, without its newline. Fails if the bot has exited. */
int bot_read_line(Bot *bot, char *line, size_t size);

/* Skip lines until one starts with `prefix`, and leave it in `line`. */
int bot_wait_for(Bot *bot, const char *prefix, char *line, size_t size);

/* Ask the bot to quit, then reap it. */
int bot_stop(Bot *bot);

#endif
