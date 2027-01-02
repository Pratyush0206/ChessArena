#ifndef QUEUE_H
#define QUEUE_H

#include <pthread.h>

#define QUEUE_SIZE 32

typedef struct {
    int number;
    int white;
    int black;
} Game;

typedef struct {
    Game games[QUEUE_SIZE];
    int added;
    int taken;
    pthread_mutex_t mutex;
    pthread_cond_t changed;
} GameQueue;

int queue_init(GameQueue *queue);
int queue_add(GameQueue *queue, const Game *game);
void queue_take(GameQueue *queue, Game *game);
int queue_destroy(GameQueue *queue);

#endif
