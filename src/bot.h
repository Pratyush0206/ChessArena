#ifndef BOT_H
#define BOT_H

#include <stddef.h>
#include <sys/types.h>

#define LINE_SIZE 8192

typedef struct {
    const char *name;
    pid_t pid;
    int write_fd;
    int read_fd;
    char buffer[LINE_SIZE];
    size_t buffer_length;
    size_t buffer_position;
} Bot;

int bot_start(Bot *bot, const char *name, const char *path, long memory_mb);
int bot_setup(Bot *bot, int skill);
int bot_send(Bot *bot, const char *command);
int bot_send_position(Bot *bot, const char *moves);
int bot_read_line(Bot *bot, char *line, size_t size);
int bot_wait_for(Bot *bot, const char *start, char *line, size_t size);
int bot_stop(Bot *bot);

#endif
