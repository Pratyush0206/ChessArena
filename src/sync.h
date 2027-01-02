#ifndef SYNC_H
#define SYNC_H

#include <pthread.h>

void sync_lock(pthread_mutex_t *mutex);
void sync_unlock(pthread_mutex_t *mutex);
void sync_wait(pthread_cond_t *condition, pthread_mutex_t *mutex);
void sync_wake_one(pthread_cond_t *condition);
void sync_wake_all(pthread_cond_t *condition);

#endif
