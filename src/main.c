#include "../include/common.h"
#include "../include/ipc.h"
#include "../include/worker.h"
#include <dirent.h>
#include <sys/stat.h>

static int collect_files(const char* folder, char files[][MAX_PATH], int max) {
    DIR* d = opendir(folder);
    if (!d) { perror("opendir"); return 0; }
    int n = 0;
    struct dirent* entry;
    while ((entry = readdir(d)) != NULL && n < max) {
        if (entry->d_name[0] == '.') continue;
        char* ext = strrchr(entry->d_name, '.');
        if (!ext) continue;
        if (strcasecmp(ext, ".jpg") == 0 || strcasecmp(ext, ".png") == 0
            || strcasecmp(ext, ".jpeg") == 0)
            snprintf(files[n++], MAX_PATH, "%s/%s", folder, entry->d_name);
    }
    closedir(d);
    return n;
}

static double dispatch(const char* input, const char* output,
                        int filter, int num_procs, int num_threads) {
    struct stat st;
    if (stat(output, &st) != 0) mkdir(output, 0755);

    char files[MAX_FILES][MAX_PATH];
    int  nfiles = collect_files(input, files, MAX_FILES);
    if (nfiles == 0) {
        printf("[Dispatcher] Aucune image trouvee.\n");
        return 0.0;
    }
    printf("[Dispatcher] %d images | %d processus x %d threads\n",
           nfiles, num_procs, num_threads);

    int    mqid    = create_msg_queue();
    int    shm_id  = create_shm();

    sem_unlink("/img_sem");
    sem_t* task_sem = sem_open("/img_sem", O_CREAT, 0666, 0);

    int pipes[num_procs][2];
    for (int i = 0; i < num_procs; i++)
        pipe(pipes[i]);

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    /* Fork des workers */
    for (int i = 0; i < num_procs; i++) {
        pid_t pid = fork();
        if (pid == 0) {
            close(pipes[i][0]);
            worker_process(i, num_threads, pipes[i][1],
                           mqid, task_sem, shm_id, filter);
            exit(0);
        }
        close(pipes[i][1]);
    }

    /* Sleeping Barber : envoyer taches + signaler */
    for (int i = 0; i < nfiles; i++) {
        Task t;
        t.mtype = 1;
        strncpy(t.filepath, files[i], MAX_PATH - 1);
        strncpy(t.outdir,   output,   MAX_PATH - 1);
        t.filepath[MAX_PATH-1] = '\0';
        t.outdir[MAX_PATH-1]   = '\0';
        t.filter = filter;
        send_task(mqid, &t);
        sem_post(task_sem);
    }

    /* Sentinel STOP par processus */
    for (int i = 0; i < num_procs; i++) {
        Task stop;
        stop.mtype = 1;
        strncpy(stop.filepath, "STOP", MAX_PATH);
        strncpy(stop.outdir,   output, MAX_PATH);
        stop.filter = filter;
        send_task(mqid, &stop);
        sem_post(task_sem);
    }

    /* Collecter resultats via pipe */
    int total_ok = 0, total_err = 0;
    for (int i = 0; i < num_procs; i++) {
        Result res;
        read(pipes[i][0], &res, sizeof(Result));
        close(pipes[i][0]);
        total_ok  += res.ok;
        total_err += res.errors;
    }

    for (int i = 0; i < num_procs; i++)
        wait(NULL);

    clock_gettime(CLOCK_MONOTONIC, &t1);
    double elapsed = (t1.tv_sec  - t0.tv_sec) +
                     (t1.tv_nsec - t0.tv_nsec) / 1e9;

    SharedData* shm = attach_shm(shm_id);
    printf("[Dispatcher] OK=%d ERR=%d SharedCounter=%d Temps=%.2fs\n",
           total_ok, total_err, shm->total_processed, elapsed);
    detach_shm(shm);

    sem_close(task_sem);
    sem_unlink("/img_sem");
    destroy_msg_queue(mqid);
    destroy_shm(shm_id);

    return elapsed;
}

static void run_benchmark(const char* input, const char* output, int filter) {
    int configs[][2] = {{1,1},{1,2},{2,1},{2,2},{4,1},{4,2},{4,4}};
    int n = sizeof(configs) / sizeof(configs[0]);
    double baseline = 0.0;

    printf("\n========================================\n");
    printf("  BENCHMARK — Parallel Image Processor\n");
    printf("========================================\n\n");

    for (int i = 0; i < n; i++) {
        int p = configs[i][0], t = configs[i][1];
        char tmp[MAX_PATH];
        snprintf(tmp, MAX_PATH, "%s/bench_P%dT%d", output, p, t);
        double elapsed = dispatch(input, tmp, filter, p, t);
        if (i == 0) baseline = elapsed;
        double speedup = (baseline > 0) ? baseline / elapsed : 1.0;
        printf("  P%-2d x T%-2d -> %.2fs  speedup: %.2fx\n",
               p, t, elapsed, speedup);
    }
    printf("\n========================================\n");
}

int main(int argc, char* argv[]) {
    int  num_procs   = 2;
    int  num_threads = 2;
    int  filter      = FILTER_GRAYSCALE;
    int  benchmark   = 0;
    char input[MAX_PATH]  = "./test_images";
    char output[MAX_PATH] = "./output_images";

    for (int i = 1; i < argc; i++) {
        if      (strcmp(argv[i], "--processes") == 0) num_procs   = atoi(argv[++i]);
        else if (strcmp(argv[i], "--threads")   == 0) num_threads = atoi(argv[++i]);
        else if (strcmp(argv[i], "--input")     == 0) strncpy(input,  argv[++i], MAX_PATH);
        else if (strcmp(argv[i], "--output")    == 0) strncpy(output, argv[++i], MAX_PATH);
        else if (strcmp(argv[i], "--benchmark") == 0) benchmark = 1;
        else if (strcmp(argv[i], "--filter")    == 0) {
            char* f = argv[++i];
            if      (strcmp(f, "grayscale") == 0) filter = FILTER_GRAYSCALE;
            else if (strcmp(f, "resize")    == 0) filter = FILTER_RESIZE;
            else if (strcmp(f, "blur")      == 0) filter = FILTER_BLUR;
            else if (strcmp(f, "sepia")     == 0) filter = FILTER_SEPIA;
        }
    }

    if (benchmark)
        run_benchmark(input, output, filter);
    else {
        double t = dispatch(input, output, filter, num_procs, num_threads);
        printf("\n  Filter=%d  P=%d  T=%d  Temps=%.2fs\n\n",
               filter, num_procs, num_threads, t);
    }
    return 0;
}
