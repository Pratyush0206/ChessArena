#include "stop.h"

#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static pthread_t signal_thread;
static sigset_t stop_signals;
static atomic_bool stopping;
static int stop_pipe[2];

void stop_now(void)
{
    atomic_store(&stopping, true);
    if (write(stop_pipe[1], "x", 1) < 0) {
        perror("write");
    }
}

static void *wait_for_signal(void *argument)
{
    int signal_number;
    int error;

    (void)argument;
    error = sigwait(&stop_signals, &signal_number);
    if (error != 0) {
        fprintf(stderr, "sigwait: %s\n", strerror(error));
    }
    stop_now();
    return NULL;
}

int stop_start(void)
{
    int error;

    atomic_store(&stopping, false);
    if (pipe2(stop_pipe, O_CLOEXEC) < 0) {
        perror("pipe2");
        return -1;
    }

    sigemptyset(&stop_signals);
    sigaddset(&stop_signals, SIGINT);
    sigaddset(&stop_signals, SIGTERM);
    error = pthread_sigmask(SIG_BLOCK, &stop_signals, NULL);
    if (error != 0) {
        fprintf(stderr, "pthread_sigmask: %s\n", strerror(error));
        return -1;
    }

    error = pthread_create(&signal_thread, NULL, wait_for_signal, NULL);
    if (error != 0) {
        fprintf(stderr, "pthread_create: %s\n", strerror(error));
        return -1;
    }
    return 0;
}

int stop_finish(void)
{
    int error;

    error = pthread_cancel(signal_thread);
    if (error != 0) {
        fprintf(stderr, "pthread_cancel: %s\n", strerror(error));
        return -1;
    }
    error = pthread_join(signal_thread, NULL);
    if (error != 0) {
        fprintf(stderr, "pthread_join: %s\n", strerror(error));
        return -1;
    }
    if (close(stop_pipe[0]) < 0) {
        perror("close");
        return -1;
    }
    if (close(stop_pipe[1]) < 0) {
        perror("close");
        return -1;
    }
    return 0;
}

bool stop_requested(void)
{
    return atomic_load(&stopping);
}

int stop_fd(void)
{
    return stop_pipe[0];
}
