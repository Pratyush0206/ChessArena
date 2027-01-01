#include "bot.h"
#include "stop.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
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
    sigset_t no_signals;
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
    if (setpgid(0, 0) < 0) {
        child_fail("bot: setpgid failed\n");
    }
    sigemptyset(&no_signals);
    if (sigprocmask(SIG_SETMASK, &no_signals, NULL) < 0) {
        child_fail("bot: sigprocmask failed\n");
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

static long long current_time_ms(void)
{
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) {
        perror("clock_gettime");
        exit(1);
    }
    return (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

void bot_set_deadline(Bot *bot, int limit_ms)
{
    bot->deadline_ms = current_time_ms() + limit_ms;
    bot->timed_out = false;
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
    bot_set_deadline(bot, REPLY_LIMIT_MS);
    return 0;
}

int bot_setup(Bot *bot, int skill)
{
    char line[LINE_SIZE];
    char command[64];

    bot_set_deadline(bot, REPLY_LIMIT_MS);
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

static int wait_for_data(Bot *bot)
{
    struct pollfd items[2];
    long long remaining;
    int ready;

    while (1) {
        remaining = bot->deadline_ms - current_time_ms();
        if (remaining <= 0) {
            fprintf(stderr, "%s: did not answer in time\n", bot->name);
            bot->timed_out = true;
            return -1;
        }

        items[0].fd = bot->read_fd;
        items[0].events = POLLIN;
        items[0].revents = 0;
        items[1].fd = stop_fd();
        items[1].events = POLLIN;
        items[1].revents = 0;
        ready = poll(items, 2, (int)remaining);
        if (ready < 0 && errno != EINTR) {
            perror("poll");
            return -1;
        }
        if (stop_requested()) {
            return -1;
        }
        if (ready > 0 && items[0].revents != 0) {
            return 0;
        }
    }
}

static int fill_buffer(Bot *bot)
{
    ssize_t count;

    if (wait_for_data(bot) < 0) {
        return -1;
    }
    count = read(bot->read_fd, bot->buffer, sizeof(bot->buffer));
    if (count < 0) {
        fprintf(stderr, "%s: read: %s\n", bot->name, strerror(errno));
        return -1;
    }
    if (count == 0) {
        fprintf(stderr, "%s: exited unexpectedly\n", bot->name);
        return -1;
    }
    bot->buffer_length = (size_t)count;
    bot->buffer_position = 0;
    return 0;
}

int bot_read_line(Bot *bot, char *line, size_t size)
{
    size_t length = 0;
    char letter;

    while (1) {
        if (bot->buffer_position == bot->buffer_length) {
            if (fill_buffer(bot) < 0) {
                return -1;
            }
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

static int wait_for_exit(Bot *bot)
{
    struct timespec pause;
    long long end_ms;
    pid_t pid;

    pause.tv_sec = 0;
    pause.tv_nsec = 5000000;
    end_ms = current_time_ms() + QUIT_LIMIT_MS;

    while (current_time_ms() < end_ms) {
        pid = waitpid(bot->pid, NULL, WNOHANG);
        if (pid == bot->pid) {
            return 0;
        }
        if (pid < 0 && errno != EINTR) {
            perror("waitpid");
            return -1;
        }
        if (nanosleep(&pause, NULL) < 0 && errno != EINTR) {
            perror("nanosleep");
            return -1;
        }
    }
    return -1;
}

static int kill_bot(Bot *bot)
{
    if (kill(bot->pid, SIGKILL) < 0) {
        perror("kill");
        return -1;
    }
    while (waitpid(bot->pid, NULL, 0) < 0) {
        if (errno != EINTR) {
            perror("waitpid");
            return -1;
        }
    }
    return 0;
}

int bot_stop(Bot *bot)
{
    int status = 0;

    if (!bot->timed_out) {
        if (bot_send(bot, "quit\n") < 0) {
            status = -1;
        }
    }
    if (close_fd(bot->write_fd) < 0) {
        status = -1;
    }
    if (close_fd(bot->read_fd) < 0) {
        status = -1;
    }

    if (!bot->timed_out) {
        if (wait_for_exit(bot) == 0) {
            return status;
        }
    }
    if (kill_bot(bot) < 0) {
        status = -1;
    }
    return status;
}
