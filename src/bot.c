#include "bot.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

/* Report an error from the child. perror() may take locks, so it is not safe
 * between fork and exec in a threaded program. write() is. */
static void child_fail(const char *msg)
{
    ssize_t ignored = write(STDERR_FILENO, msg, strlen(msg));
    (void)ignored;
    _exit(127);
}

/* Runs in the child, between fork and exec. */
static void run_child(const char *path, int in, int out, long mem_mb)
{
    struct rlimit cap;
    cap.rlim_cur = cap.rlim_max = (rlim_t)mem_mb * 1024 * 1024;
    char *const argv[] = { (char *)path, NULL };

    /* dup2 copies do not inherit close-on-exec, so only these two survive. */
    if (dup2(in, STDIN_FILENO) < 0 || dup2(out, STDOUT_FILENO) < 0)
        child_fail("bot: dup2 failed\n");

    /* An ignored signal stays ignored after exec, so undo what main did. */
    if (signal(SIGPIPE, SIG_DFL) == SIG_ERR)
        child_fail("bot: signal failed\n");

    if (setrlimit(RLIMIT_AS, &cap) < 0)
        child_fail("bot: setrlimit failed\n");

    execv(path, argv);
    child_fail("bot: could not run the bot program\n");
}

int bot_start(Bot *bot, const char *name, const char *path, long mem_mb)
{
    int in[2], out[2];      /* [0] is the read end, [1] is the write end */

    /* O_CLOEXEC stops other bots from inheriting these pipes. */
    if (pipe2(in, O_CLOEXEC) < 0) {
        perror("pipe2");
        return -1;
    }
    if (pipe2(out, O_CLOEXEC) < 0) {
        perror("pipe2");
        close(in[0]);
        close(in[1]);
        return -1;
    }

    pid_t pid = fork();
    if (pid == 0)
        run_child(path, in[0], out[1], mem_mb);     /* never returns */

    /* The parent keeps only its own ends. If it kept out[1] open, it would
     * never see end-of-file when the bot dies. */
    close(in[0]);
    close(out[1]);
    if (pid < 0) {
        perror("fork");
        close(in[1]);
        close(out[0]);
        return -1;
    }

    bot->name = name;
    bot->pid = pid;
    bot->to_bot = in[1];
    bot->from_bot = out[0];
    bot->len = 0;
    return 0;
}

int bot_init_uci(Bot *bot, int skill)
{
    char line[LINE_MAX_LEN];

    if (bot_send(bot, "uci") < 0 ||
        bot_wait_for(bot, "uciok", line, sizeof line) < 0)
        return -1;
    if (bot_send(bot, "setoption name Threads value 1") < 0 ||
        bot_send(bot, "setoption name Hash value 16") < 0)
        return -1;
    if (skill >= 0 &&
        bot_send(bot, "setoption name Skill Level value %d", skill) < 0)
        return -1;
    if (bot_send(bot, "isready") < 0)
        return -1;
    return bot_wait_for(bot, "readyok", line, sizeof line);
}

int bot_send(Bot *bot, const char *fmt, ...)
{
    char cmd[LINE_MAX_LEN];
    va_list args;

    va_start(args, fmt);
    int n = vsnprintf(cmd, sizeof cmd - 1, fmt, args);
    va_end(args);
    if (n < 0 || (size_t)n >= sizeof cmd - 1) {
        fprintf(stderr, "%s: command is too long\n", bot->name);
        return -1;
    }
    cmd[n++] = '\n';

    /* write() may accept only part of the data, so loop until it is all sent. */
    for (size_t done = 0; done < (size_t)n; ) {
        ssize_t w = write(bot->to_bot, cmd + done, (size_t)n - done);
        if (w < 0 && errno == EINTR)
            continue;
        if (w < 0) {
            fprintf(stderr, "%s: write: %s\n", bot->name, strerror(errno));
            return -1;
        }
        done += (size_t)w;
    }
    return 0;
}

int bot_read_line(Bot *bot, char *line, size_t size)
{
    for (;;) {
        /* First use what is already buffered: one read can hold many lines. */
        char *newline = memchr(bot->buf, '\n', bot->len);
        if (newline) {
            size_t n = (size_t)(newline - bot->buf);
            if (n >= size) {
                fprintf(stderr, "%s: line is too long\n", bot->name);
                return -1;
            }
            memcpy(line, bot->buf, n);
            line[n] = '\0';
            bot->len -= n + 1;
            memmove(bot->buf, newline + 1, bot->len);
            return 0;
        }
        if (bot->len == sizeof bot->buf) {
            fprintf(stderr, "%s: line is too long\n", bot->name);
            return -1;
        }

        /* No full line yet, so read more after the partial one. */
        ssize_t r = read(bot->from_bot, bot->buf + bot->len,
                         sizeof bot->buf - bot->len);
        if (r < 0 && errno == EINTR)
            continue;
        if (r < 0) {
            fprintf(stderr, "%s: read: %s\n", bot->name, strerror(errno));
            return -1;
        }
        if (r == 0) {
            fprintf(stderr, "%s: exited unexpectedly\n", bot->name);
            return -1;
        }
        bot->len += (size_t)r;
    }
}

int bot_wait_for(Bot *bot, const char *prefix, char *line, size_t size)
{
    do {
        if (bot_read_line(bot, line, size) < 0)
            return -1;
    } while (strncmp(line, prefix, strlen(prefix)) != 0);
    return 0;
}

int bot_stop(Bot *bot)
{
    int result = 0;

    /* If the bot is already dead this fails, but it must still be reaped. */
    if (bot_send(bot, "quit") < 0)
        result = -1;
    if (close(bot->to_bot) < 0) {
        perror("close");
        result = -1;
    }
    if (close(bot->from_bot) < 0) {
        perror("close");
        result = -1;
    }
    while (waitpid(bot->pid, NULL, 0) < 0) {
        if (errno != EINTR) {
            perror("waitpid");
            return -1;
        }
    }
    return result;
}
