#ifndef SYNC_H
#define SYNC_H

#include <pthread.h>

void sync_lock(pthread_mutex_t *mutex);
void sync_unlock(pthread_mutex_t *mutex);

#endif
