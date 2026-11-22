#pragma once
#include <pthread.h>


static int  s;
static pthread_t tcp_worker_thread;
static pthread_t command_thread;
static pthread_cond_t exit_cond;
static pthread_mutex_t exit_cond_lock;

static pthread_cond_t cond;
#define SOCKET_ERROR -1


void start_tcp();