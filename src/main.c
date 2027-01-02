#include "game.h"
#include "referee.h"
#include "stop.h"

#include <errno.h>
#include <getopt.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define PLAYER_COUNT 6
#define GAME_COUNT 3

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

static void set_player(Player *player, const char *name, const char *path,
                       int skill)
{
    player->name = name;
    player->path = path;
    player->skill = skill;
}

static void create_players(Player *players, const char *stockfish)
{
    set_player(&players[0], "SF-0", stockfish, 0);
    set_player(&players[1], "SF-5", stockfish, 5);
    set_player(&players[2], "SF-10", stockfish, 10);
    set_player(&players[3], "SF-20", stockfish, 20);
    set_player(&players[4], "Slow", "./slow_bot", 0);
    set_player(&players[5], "Cheater", "./cheater_bot", 0);
}

static int check_players(const Player *players)
{
    int i;

    for (i = 0; i < PLAYER_COUNT; i++) {
        if (access(players[i].path, X_OK) < 0) {
            perror(players[i].path);
            return -1;
        }
    }
    return 0;
}

static int play_games(const Player *players, int move_ms, long memory_mb)
{
    const int games[GAME_COUNT][2] = {{1, 4}, {5, 3}, {1, 3}};
    const Player *white;
    const Player *black;
    GameResult result;
    int i;

    for (i = 0; i < GAME_COUNT; i++) {
        white = &players[games[i][0]];
        black = &players[games[i][1]];
        if (game_play(i + 1, white, black, move_ms, memory_mb,
                      &result) < 0) {
            return -1;
        }
        print_result(white, black, &result);
    }
    return 0;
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
    Player players[PLAYER_COUNT];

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
    create_players(players, path);
    if (check_players(players) < 0) {
        fprintf(stderr, "Run make, then start the arena from its folder.\n");
        return 1;
    }
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        perror("signal");
        return 1;
    }
    if (stop_start() < 0) {
        return 1;
    }
    if (referee_start(path, memory_mb) < 0) {
        if (stop_requested()) {
            printf("Stopped by a signal.\n");
        } else {
            fprintf(stderr, "Could not start the referee.\n");
        }
        stop_finish();
        return 1;
    }

    if (play_games(players, move_ms, memory_mb) < 0) {
        if (stop_requested()) {
            printf("Stopped by a signal.\n");
        } else {
            fprintf(stderr, "The games were stopped because of an error.\n");
        }
        exit_code = 1;
    }

    if (referee_stop() < 0) {
        exit_code = 1;
    }
    if (stop_finish() < 0) {
        exit_code = 1;
    }
    if (check_no_children() < 0) {
        exit_code = 1;
    }
    return exit_code;
}
