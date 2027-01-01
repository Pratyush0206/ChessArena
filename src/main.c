#include "game.h"
#include "referee.h"

#include <errno.h>
#include <getopt.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static void usage(const char *prog)
{
    printf("Usage: %s [options]\n"
           "  --stockfish PATH  Stockfish program (default: stockfish from PATH)\n"
           "  --movetime MS     thinking time per move (default: 100)\n"
           "  --memory MB       memory cap for each bot (default: 1024)\n"
           "  --help            show this text\n", prog);
}

/* Parse a whole number of at least 1, or exit with an error. */
static long parse_number(const char *option, const char *text)
{
    char *end;
    errno = 0;
    long n = strtol(text, &end, 10);
    if (errno || end == text || *end || n < 1 || n > 1000000) {
        fprintf(stderr, "--%s needs a number from 1 to 1000000\n", option);
        exit(EXIT_FAILURE);
    }
    return n;
}

/* Turn a program name into a path, as the shell does. This is done here
 * because execvp, which searches PATH itself, is not safe to call between
 * fork and exec in a threaded program. */
static int find_program(const char *name, char *path, size_t size)
{
    if (strchr(name, '/')) {
        snprintf(path, size, "%s", name);
        return access(path, X_OK);
    }
    const char *dir = getenv("PATH");
    while (dir && *dir) {
        int n = (int)strcspn(dir, ":");
        snprintf(path, size, "%.*s/%s", n, dir, name);
        if (access(path, X_OK) == 0)
            return 0;
        dir += n + (dir[n] == ':');
    }
    return -1;
}

int main(int argc, char **argv)
{
    const char *stockfish = "stockfish";
    int move_ms = 100;
    long mem_mb = 1024;

    static const struct option options[] = {
        { "stockfish", required_argument, NULL, 's' },
        { "movetime",  required_argument, NULL, 't' },
        { "memory",    required_argument, NULL, 'm' },
        { "help",      no_argument,       NULL, 'h' },
        { 0 }
    };
    int opt;
    while ((opt = getopt_long(argc, argv, "", options, NULL)) != -1) {
        switch (opt) {
        case 's': stockfish = optarg; break;
        case 't': move_ms = (int)parse_number("movetime", optarg); break;
        case 'm': mem_mb = parse_number("memory", optarg); break;
        case 'h': usage(argv[0]); return EXIT_SUCCESS;
        default:  usage(argv[0]); return EXIT_FAILURE;
        }
    }

    char path[PATH_MAX];
    if (find_program(stockfish, path, sizeof path) < 0) {
        fprintf(stderr, "Cannot find %s. Install it or use --stockfish PATH.\n",
                stockfish);
        return EXIT_FAILURE;
    }

    /* Writing to a dead bot must return an error, not kill the arena. */
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        perror("signal");
        return EXIT_FAILURE;
    }

    if (referee_start(path, mem_mb) < 0) {
        fprintf(stderr, "Could not start the referee.\n");
        return EXIT_FAILURE;
    }

    const Player white = { "SF-5", path, 5 };
    const Player black = { "SF-20", path, 20 };
    GameResult result;
    int status = game_play(&white, &black, move_ms, mem_mb, &result);

    if (status < 0)
        fprintf(stderr, "The game was stopped because of an error.\n");
    else if (result.winner < 0)
        printf("Result: draw (%s) after %d half-moves\n",
               result.reason, result.half_moves);
    else
        printf("Result: %s beat %s (%s) after %d half-moves\n",
               result.winner == 0 ? white.name : black.name,
               result.winner == 0 ? black.name : white.name,
               result.reason, result.half_moves);

    if (referee_stop() < 0)
        status = -1;

    /* waitpid fails with ECHILD only when no children are left at all. */
    if (waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD)
        printf("All child processes were reaped.\n");
    else {
        fprintf(stderr, "Some child processes were not reaped.\n");
        status = -1;
    }
    return status < 0 ? EXIT_FAILURE : EXIT_SUCCESS;
}
