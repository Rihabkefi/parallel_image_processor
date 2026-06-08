#ifndef COMMON_H
#define COMMON_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/msg.h>
#include <fcntl.h>
#include <time.h>

#define MAX_PATH     512
#define MAX_FILES    256

/* Filtres disponibles */
#define FILTER_GRAYSCALE  0
#define FILTER_RESIZE     1
#define FILTER_BLUR       2
#define FILTER_SEPIA      3

/* Task envoyée via message queue */
typedef struct {
    long  mtype;
    char  filepath[MAX_PATH];
    char  outdir[MAX_PATH];
    int   filter;
} Task;

/* Résultat envoyé via pipe */
typedef struct {
    int ok;
    int errors;
} Result;

/* Shared memory — compteur global */
typedef struct {
    int total_processed;
} SharedData;

#endif
