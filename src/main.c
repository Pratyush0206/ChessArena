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

static void print_usage(void)
{
    printf("Usage: ./arena [options]\n");
    printf("  --stockfish PATH  Stockfish program (default: search PATH)\n");
    printf("  --movetime MS     thinking time per move (default: 100)\n");
    printf("  --memory MB       memory cap for each bot (default: 1024)\n");
    printf("  --help            show this text\n");
}

static long read_number(const char *text)
{
    char *end;
    long number;

    errno = 0;
    number = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0') {
        fprintf(stderr, "Not a number: %s\n", text);
        exit(1);
    }
    if (number < 1 || number > 1000000) {
        fprintf(stderr, "Number must be from 1 to 1000000: %s\n", text);
        exit(1);
    }
    return number;
}

static int find_program(const char *name, char *path, size_t size)
{
    const char *path_variable;
    char *folders;
    char *folder;
    char *rest;

    if (strchr(name, '/') != NULL) {
        snprintf(path, size, "%s", name);
        return access(path, X_OK);
    }

    path_variable = getenv("PATH");
    if (path_variable == NULL) {
        return -1;
    }
    folders = strdup(path_variable);
    if (folders == NULL) {
        perror("strdup");
        return -1;
    }

    folder = strtok_r(folders, ":", &rest);
    while (folder != NULL) {
        snprintf(path, size, "%s/%s", folder, name);
        if (access(path, X_OK) == 0) {
            free(folders);
            return 0;
        }
        folder = strtok_r(NULL, ":", &rest);
    }
    free(folders);
    return -1;
}

static void print_result(const Player *white, const Player *black,
                         const GameResult *result)
{
    if (result->winner == WHITE) {
        printf("Result: %s beat %s", white->name, black->name);
    } else if (result->winner == BLACK) {
        printf("Result: %s beat %s", black->name, white->name);
    } else {
        printf("Result: draw");
    }
    printf(" (%s) after %d half-moves\n", result->reason, result->half_moves);
}

static int check_no_children(void)
{
    if (waitpid(-1, NULL, WNOHANG) < 0 && errno == ECHILD) {
        printf("All child processes were reaped.\n");
        return 0;
    }
    fprintf(stderr, "Some child processes were not reaped.\n");
    return -1;
}

int main(int argc, char **argv)
{
    static const struct option options[] = {
        {"stockfish", required_argument, NULL, 's'},
        {"movetime", required_argument, NULL, 't'},
        {"memory", required_argument, NULL, 'm'},
        {"help", no_argument, NULL, 'h'},
        {NULL, 0, NULL, 0}
    };
    const char *stockfish = "stockfish";
    char path[PATH_MAX];
    int move_ms = 100;
    long memory_mb = 1024;
    int exit_code = 0;
    int option;
    Player white;
    Player black;
    GameResult result;

    option = getopt_long(argc, argv, "", options, NULL);
    while (option != -1) {
        if (option == 's') {
            stockfish = optarg;
        } else if (option == 't') {
            move_ms = (int)read_number(optarg);
        } else if (option == 'm') {
            memory_mb = read_number(optarg);
        } else if (option == 'h') {
            print_usage();
            return 0;
        } else {
            print_usage();
            return 1;
        }
        option = getopt_long(argc, argv, "", options, NULL);
    }

    if (find_program(stockfish, path, sizeof(path)) < 0) {
        fprintf(stderr, "Cannot find %s. Install it or use --stockfish PATH.\n",
                stockfish);
        return 1;
    }
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        perror("signal");
        return 1;
    }
    if (referee_start(path, memory_mb) < 0) {
        fprintf(stderr, "Could not start the referee.\n");
        return 1;
    }

    white.name = "SF-5";
    white.path = path;
    white.skill = 5;
    black.name = "SF-20";
    black.path = path;
    black.skill = 20;

    if (game_play(&white, &black, move_ms, memory_mb, &result) < 0) {
        fprintf(stderr, "The game was stopped because of an error.\n");
        exit_code = 1;
    } else {
        print_result(&white, &black, &result);
    }

    if (referee_stop() < 0) {
        exit_code = 1;
    }
    if (check_no_children() < 0) {
        exit_code = 1;
    }
    return exit_code;
}
