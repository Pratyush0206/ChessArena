#include "bot.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

static void child_fail(const char *message)
{
    if (write(STDERR_FILENO, message, strlen(message)) < 0) {
        _exit(126);
    }
    _exit(127);
}

static void run_child(const char *path, int input_fd, int output_fd,
                      long memory_mb)
{
    struct rlimit limit;
    char *arguments[2];

    if (dup2(input_fd, STDIN_FILENO) < 0) {
        child_fail("bot: dup2 failed\n");
    }
    if (dup2(output_fd, STDOUT_FILENO) < 0) {
        child_fail("bot: dup2 failed\n");
    }
    if (signal(SIGPIPE, SIG_DFL) == SIG_ERR) {
        child_fail("bot: signal failed\n");
    }

    limit.rlim_cur = (rlim_t)memory_mb * 1024 * 1024;
    limit.rlim_max = (rlim_t)memory_mb * 1024 * 1024;
    if (setrlimit(RLIMIT_AS, &limit) < 0) {
        child_fail("bot: setrlimit failed\n");
    }

    arguments[0] = (char *)path;
    arguments[1] = NULL;
    execv(path, arguments);
    child_fail("bot: could not run the program\n");
}

static int close_fd(int fd)
{
    if (close(fd) < 0) {
        perror("close");
        return -1;
    }
    return 0;
}

int bot_start(Bot *bot, const char *name, const char *path, long memory_mb)
{
    int input_pipe[2];
    int output_pipe[2];
    pid_t pid;

    if (pipe2(input_pipe, O_CLOEXEC) < 0) {
        perror("pipe2");
        return -1;
    }
    if (pipe2(output_pipe, O_CLOEXEC) < 0) {
        perror("pipe2");
        close_fd(input_pipe[0]);
        close_fd(input_pipe[1]);
        return -1;
    }

    pid = fork();
    if (pid < 0) {
        perror("fork");
        close_fd(input_pipe[0]);
        close_fd(input_pipe[1]);
        close_fd(output_pipe[0]);
        close_fd(output_pipe[1]);
        return -1;
    }
    if (pid == 0) {
        run_child(path, input_pipe[0], output_pipe[1], memory_mb);
    }

    close_fd(input_pipe[0]);
    close_fd(output_pipe[1]);

    bot->name = name;
    bot->pid = pid;
    bot->write_fd = input_pipe[1];
    bot->read_fd = output_pipe[0];
    bot->buffer_length = 0;
    bot->buffer_position = 0;
    return 0;
}

int bot_setup(Bot *bot, int skill)
{
    char line[LINE_SIZE];
    char command[64];

    if (bot_send(bot, "uci\n") < 0) {
        return -1;
    }
    if (bot_wait_for(bot, "uciok", line, sizeof(line)) < 0) {
        return -1;
    }
    if (bot_send(bot, "setoption name Threads value 1\n") < 0) {
        return -1;
    }
    if (bot_send(bot, "setoption name Hash value 16\n") < 0) {
        return -1;
    }
    snprintf(command, sizeof(command),
             "setoption name Skill Level value %d\n", skill);
    if (bot_send(bot, command) < 0) {
        return -1;
    }
    if (bot_send(bot, "isready\n") < 0) {
        return -1;
    }
    if (bot_wait_for(bot, "readyok", line, sizeof(line)) < 0) {
        return -1;
    }
    return 0;
}

int bot_send(Bot *bot, const char *command)
{
    size_t length = strlen(command);
    size_t sent = 0;
    ssize_t count;

    while (sent < length) {
        count = write(bot->write_fd, command + sent, length - sent);
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            fprintf(stderr, "%s: write: %s\n", bot->name, strerror(errno));
            return -1;
        }
        sent = sent + (size_t)count;
    }
    return 0;
}

int bot_send_position(Bot *bot, const char *moves)
{
    char command[LINE_SIZE];

    if (strlen(moves) == 0) {
        return bot_send(bot, "position startpos\n");
    }
    snprintf(command, sizeof(command), "position startpos moves %s\n", moves);
    return bot_send(bot, command);
}

int bot_read_line(Bot *bot, char *line, size_t size)
{
    size_t length = 0;
    ssize_t count;
    char letter;

    while (1) {
        if (bot->buffer_position == bot->buffer_length) {
            count = read(bot->read_fd, bot->buffer, sizeof(bot->buffer));
            if (count < 0) {
                if (errno == EINTR) {
                    continue;
                }
                fprintf(stderr, "%s: read: %s\n", bot->name, strerror(errno));
                return -1;
            }
            if (count == 0) {
                fprintf(stderr, "%s: exited unexpectedly\n", bot->name);
                return -1;
            }
            bot->buffer_length = (size_t)count;
            bot->buffer_position = 0;
        }

        letter = bot->buffer[bot->buffer_position];
        bot->buffer_position = bot->buffer_position + 1;

        if (letter == '\n') {
            line[length] = '\0';
            return 0;
        }
        if (length == size - 1) {
            fprintf(stderr, "%s: line is too long\n", bot->name);
            return -1;
        }
        line[length] = letter;
        length = length + 1;
    }
}

int bot_wait_for(Bot *bot, const char *start, char *line, size_t size)
{
    while (1) {
        if (bot_read_line(bot, line, size) < 0) {
            return -1;
        }
        if (strncmp(line, start, strlen(start)) == 0) {
            return 0;
        }
    }
}

int bot_stop(Bot *bot)
{
    int status = 0;

    if (bot_send(bot, "quit\n") < 0) {
        status = -1;
    }
    if (close_fd(bot->write_fd) < 0) {
        status = -1;
    }
    if (close_fd(bot->read_fd) < 0) {
        status = -1;
    }
    while (waitpid(bot->pid, NULL, 0) < 0) {
        if (errno != EINTR) {
            perror("waitpid");
            return -1;
        }
    }
    return status;
}
