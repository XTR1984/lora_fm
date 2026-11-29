#pragma once
#include <pthread.h>


static int cmd_sock  = -1;   // командный сокет
static int data_sock = -1;   // сокет данных

static volatile bool tx_active = false;   // идёт приём данных для TX
static volatile bool rx_active = false;   // идёт отправка данных в RX

static pthread_t tcp_worker_thread;
static pthread_t command_thread;
static pthread_cond_t exit_cond;
static pthread_mutex_t exit_cond_lock;

static pthread_cond_t cond;
#define SOCKET_ERROR -1


void start_tcp();