#include "../include/worker.h"
#include "../include/ipc.h"

/* ─── Appliquer filtre via ImageMagick ──────────────── */

static int apply_filter(const char* src, const char* dst, int filter) {
    char cmd[MAX_PATH * 3];
    switch (filter) {
        case FILTER_GRAYSCALE:
            snprintf(cmd, sizeof(cmd),
                "convert '%s' -colorspace Gray '%s'", src, dst);
            break;
        case FILTER_RESIZE:
            snprintf(cmd, sizeof(cmd),
                "convert '%s' -resize 400x300 '%s'", src, dst);
            break;
        case FILTER_BLUR:
            snprintf(cmd, sizeof(cmd),
                "convert '%s' -blur 0x4 '%s'", src, dst);
            break;
        case FILTER_SEPIA:
            snprintf(cmd, sizeof(cmd),
                "convert '%s' -sepia-tone 80%% '%s'", src, dst);
            break;
        default:
            snprintf(cmd, sizeof(cmd),
                "convert '%s' -colorspace Gray '%s'", src, dst);
    }
    return system(cmd);
}

static void build_output_path(const char* fpath, const char* outdir,
                               char* out, size_t sz) {
    const char* fname = strrchr(fpath, '/');
    fname = fname ? fname + 1 : fpath;
    snprintf(out, sz, "%s/out_%s", outdir, fname);
}

/* ─── Philosophes Dîneurs ───────────────────────────── */
/* Chaque thread = un philosophe                         */
/* Chaque sémaphore forks[i] = une fourchette            */
/* Un philosophe doit prendre 2 fourchettes pour manger  */

static void take_forks(sem_t* forks, int id, int n) {
    int left  = id % n;
    int right = (id + 1) % n;
    /* Éviter deadlock : pair prend gauche d'abord,
       impair prend droite d'abord */
    if (id % 2 == 0) {
        sem_wait(&forks[left]);
        sem_wait(&forks[right]);
    } else {
        sem_wait(&forks[right]);
        sem_wait(&forks[left]);
    }
}

static void put_forks(sem_t* forks, int id, int n) {
    int left  = id % n;
    int right = (id + 1) % n;
    sem_post(&forks[left]);
    sem_post(&forks[right]);
}

/* ─── Thread worker ─────────────────────────────────── */

void* thread_worker(void* arg) {
    ThreadArgs* a = (ThreadArgs*)arg;
    int n_forks = 5;   /* 5 fourchettes max (problème classique) */

    for (int i = 0; i < a->num_tasks; i++) {
        char out_path[MAX_PATH];
        build_output_path(a->tasks[i].filepath,
                          a->tasks[i].outdir, out_path, MAX_PATH);

        /* Philosophe prend ses fourchettes avant d'écrire */
        take_forks(a->forks, a->thread_id % n_forks, n_forks);

        int ret = apply_filter(a->tasks[i].filepath,
                               out_path, a->tasks[i].filter);

        /* Philosophe repose ses fourchettes */
        put_forks(a->forks, a->thread_id % n_forks, n_forks);

        const char* fname = strrchr(a->tasks[i].filepath, '/');
        fname = fname ? fname + 1 : a->tasks[i].filepath;

        pthread_mutex_lock(a->lock);
        if (ret == 0) a->ok_count[0]++;
        else          a->err_count[0]++;
        pthread_mutex_unlock(a->lock);

        write_log(a->tasks[i].outdir, a->proc_id, a->thread_id,
                  fname, ret == 0 ? "OK" : "ERROR", a->log_sem);
    }
    return NULL;
}

/* ─── Process worker (Sleeping Barber) ─────────────── */

void worker_process(int proc_id, int num_threads, int pipe_fd,
                    int mqid, sem_t* task_sem,
                    int shm_id, int filter) {
    Task  local_tasks[MAX_FILES];
    int   num_tasks = 0;
    int   ok_count  = 0;
    int   err_count = 0;
    pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

    /* Sémaphore log (barbier endormi) */
    sem_t log_sem;
    sem_init(&log_sem, 0, 1);

    /* Sémaphores philosophes dîneurs — 5 fourchettes */
    sem_t forks[5];
    for (int i = 0; i < 5; i++)
        sem_init(&forks[i], 0, 1);

    /* Sleeping Barber : sem_wait = dort si rien */
    while (1) {
        sem_wait(task_sem);
        Task t;
        if (recv_task(mqid, &t) < 0) continue;
        if (strcmp(t.filepath, "STOP") == 0) break;
        t.filter = filter;
        local_tasks[num_tasks++] = t;
    }

    if (num_tasks == 0) {
        Result res = {0, 0};
        write(pipe_fd, &res, sizeof(Result));
        close(pipe_fd);
        return;
    }

    printf("[Worker-%d] %d images | %d threads\n",
           proc_id, num_tasks, num_threads);

    /* Répartir tâches entre threads */
    pthread_t  threads[64];
    ThreadArgs args[64];
    int per_thread = num_tasks / num_threads;
    int remainder  = num_tasks % num_threads;
    int start      = 0;

    for (int i = 0; i < num_threads; i++) {
        int count = per_thread + (i < remainder ? 1 : 0);
        if (count == 0) break;
        args[i].thread_id = i;
        args[i].proc_id   = proc_id;
        args[i].tasks     = &local_tasks[start];
        args[i].num_tasks = count;
        args[i].log_sem   = &log_sem;
        args[i].forks     = forks;
        args[i].ok_count  = &ok_count;
        args[i].err_count = &err_count;
        args[i].lock      = &lock;
        pthread_create(&threads[i], NULL, thread_worker, &args[i]);
        start += count;
    }

    int actual = (num_threads < num_tasks) ? num_threads : num_tasks;
    for (int i = 0; i < actual; i++)
        pthread_join(threads[i], NULL);

    /* Cleanup sémaphores */
    sem_destroy(&log_sem);
    for (int i = 0; i < 5; i++)
        sem_destroy(&forks[i]);
    pthread_mutex_destroy(&lock);

    /* Shared memory */
    SharedData* shm = attach_shm(shm_id);
    shm->total_processed += ok_count;
    detach_shm(shm);

    /* Résultat via pipe */
    Result res = { ok_count, err_count };
    write(pipe_fd, &res, sizeof(Result));
    close(pipe_fd);
    printf("[Worker-%d] done — ok=%d err=%d\n",
           proc_id, ok_count, err_count);
}
