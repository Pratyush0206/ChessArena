#include "queue.h"
#include "sync.h"

#include <stdio.h>
#include <string.h>

int queue_init(GameQueue *queue)
{
    int error;

    queue->added = 0;
    queue->taken = 0;
    error = pthread_mutex_init(&queue->mutex, NULL);
    if (error != 0) {
        fprintf(stderr, "pthread_mutex_init: %s\n", strerror(error));
        return -1;
    }
    return 0;
}

int queue_add(GameQueue *queue, const Game *game)
{
    sync_lock(&queue->mutex);
    if (queue->added == QUEUE_SIZE) {
        sync_unlock(&queue->mutex);
        fprintf(stderr, "The game queue is full.\n");
        return -1;
    }
    queue->games[queue->added] = *game;
    queue->added = queue->added + 1;
    sync_unlock(&queue->mutex);
    return 0;
}

int queue_destroy(GameQueue *queue)
{
    int error;

    error = pthread_mutex_destroy(&queue->mutex);
    if (error != 0) {
        fprintf(stderr, "pthread_mutex_destroy: %s\n", strerror(error));
        return -1;
    }
    return 0;
}
