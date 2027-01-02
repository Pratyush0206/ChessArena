#ifndef STOP_H
#define STOP_H

#include <stdbool.h>

int stop_start(void);
int stop_finish(void);
void stop_now(void);
bool stop_requested(void);
int stop_fd(void);

#endif
