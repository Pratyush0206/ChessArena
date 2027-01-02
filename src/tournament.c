#include "tournament.h"
#include "queue.h"
#include "stop.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    GameQueue queue;
    const Player *players;
    int move_ms;
    long memory_mb;
    atomic_bool failed;
} Tournament;

static const int schedule[GAME_COUNT][2] = {
    {0, 5}, {1, 4}, {2, 3},
    {4, 0}, {5, 3}, {1, 2},
    {0, 3}, {2, 4}, {5, 1},
    {2, 0}, {3, 1}, {4, 5},
    {0, 1}, {5, 2}, {3, 4}
};

static void print_result(int number, const Player *white, const Player *black,
                         const GameResult *result)
{
    if (result->winner == WHITE) {
        printf("Game %d result: %s beat %s (%s) after %d half-moves\n", number,
               white->name, black->name, result->reason, result->half_moves);
    } else if (result->winner == BLACK) {
        printf("Game %d result: %s beat %s (%s) after %d half-moves\n", number,
               black->name, white->name, result->reason, result->half_moves);
    } else {
        printf("Game %d result: %s drew with %s (%s) after %d half-moves\n",
               number, white->name, black->name, result->reason,
               result->half_moves);
    }
}

static void *run_worker(void *argument)
{
    Tournament *tournament = argument;
    const Player *white;
    const Player *black;
    GameResult result;
    Game game;
    int status;

    while (!stop_requested() && queue_take(&tournament->queue, &game)) {
        white = &tournament->players[game.white];
        black = &tournament->players[game.black];
        status = game_play(game.number, white, black, tournament->move_ms,
                           tournament->memory_mb, &result);
        if (status == 0) {
            print_result(game.number, white, black, &result);
        } else if (!stop_requested()) {
            atomic_store(&tournament->failed, true);
            stop_now();
        }
    }
    return NULL;
}

static int add_games(GameQueue *queue)
{
    Game game;
    int i;

    for (i = 0; i < GAME_COUNT; i++) {
        game.number = i + 1;
        game.white = schedule[i][0];
        game.black = schedule[i][1];
        if (queue_add(queue, &game) < 0) {
            return -1;
        }
    }
    return 0;
}

static int start_workers(Tournament *tournament, pthread_t *workers, int count)
{
    int error;
    int i;

    for (i = 0; i < count; i++) {
        error = pthread_create(&workers[i], NULL, run_worker, tournament);
        if (error != 0) {
            fprintf(stderr, "pthread_create: %s\n", strerror(error));
            return i;
        }
    }
    return count;
}

static int join_workers(pthread_t *workers, int count)
{
    int status = 0;
    int error;
    int i;

    for (i = 0; i < count; i++) {
        error = pthread_join(workers[i], NULL);
        if (error != 0) {
            fprintf(stderr, "pthread_join: %s\n", strerror(error));
            status = -1;
        }
    }
    return status;
}

int tournament_run(const Player *players, int worker_count, int move_ms,
                   long memory_mb)
{
    Tournament tournament;
    pthread_t workers[MAX_WORKERS];
    int started;
    int status = 0;

    tournament.players = players;
    tournament.move_ms = move_ms;
    tournament.memory_mb = memory_mb;
    atomic_init(&tournament.failed, false);
    if (queue_init(&tournament.queue) < 0) {
        return -1;
    }

    started = start_workers(&tournament, workers, worker_count);
    if (started < worker_count) {
        status = -1;
    } else if (add_games(&tournament.queue) < 0) {
        status = -1;
    }
    if (status < 0) {
        stop_now();
    }
    queue_close(&tournament.queue);

    if (join_workers(workers, started) < 0) {
        status = -1;
    }
    if (queue_destroy(&tournament.queue) < 0) {
        status = -1;
    }
    if (atomic_load(&tournament.failed)) {
        status = -1;
    }
    return status;
}
