#include "sync.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(int error, const char *name)
{
    if (error != 0) {
        fprintf(stderr, "%s: %s\n", name, strerror(error));
        abort();
    }
}

void sync_lock(pthread_mutex_t *mutex)
{
    check(pthread_mutex_lock(mutex), "pthread_mutex_lock");
}

void sync_unlock(pthread_mutex_t *mutex)
{
    check(pthread_mutex_unlock(mutex), "pthread_mutex_unlock");
}

void sync_wait(pthread_cond_t *condition, pthread_mutex_t *mutex)
{
    check(pthread_cond_wait(condition, mutex), "pthread_cond_wait");
}

void sync_wake_one(pthread_cond_t *condition)
{
    check(pthread_cond_signal(condition), "pthread_cond_signal");
}

void sync_wake_all(pthread_cond_t *condition)
{
    check(pthread_cond_broadcast(condition), "pthread_cond_broadcast");
}
