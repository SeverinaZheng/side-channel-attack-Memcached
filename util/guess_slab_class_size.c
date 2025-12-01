#define _POSIX_C_SOURCE 199309L
#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <sys/time.h>
#include <pthread.h>
#include <libmemcached/memcached.h>
#include <stdatomic.h>

#define MAX_KEY_SIZE 250
#define MAX_VALUE_SIZE 1024 * 1024  // 1MB
#define CHECK_INTERVAL_MS 100  // Initial check interval
#define MONITOR_TIMEOUT_MS 120000  // 2 minutes timeout

// Global counters
atomic_int total_sets = 0;
atomic_int failed_sets = 0;
atomic_bool monitor_done = false;

typedef struct {
    int thread_id;
    char *host;
    int port;
    size_t key_size;
    size_t value_size;
    int sets_per_iteration;
    memcached_st *memc;
} worker_thread_args_t;

typedef struct {
    char probe_key[MAX_KEY_SIZE];
    size_t key_size;
    size_t value_size;
    char *host;
    int port;
    memcached_st *memc;
    struct timespec insert_time;
    int evicted;
    double residence_time_ms;
} monitor_thread_args_t;

// Calculate time difference in milliseconds
double time_diff_ms(struct timespec *start, struct timespec *end) {
    double diff = (end->tv_sec - start->tv_sec) * 1000.0;
    diff += (end->tv_nsec - start->tv_nsec) / 1000000.0;
    return diff;
}

// Worker thread function - continuously sets key-value pairs
void* worker_thread(void* arg) {
    worker_thread_args_t *args = (worker_thread_args_t*)arg;
    char key[MAX_KEY_SIZE];
    char *value;
    memcached_return_t rc;
    int local_count = 0;
    
    printf("[Worker %d] Started - setting keys of size %zu with values of size %zu\n",
           args->thread_id, args->key_size, args->value_size);
    
    // Allocate value buffer
    value = malloc(args->value_size);
    if (!value) {
        fprintf(stderr, "[Worker %d] Failed to allocate value buffer\n", args->thread_id);
        return NULL;
    }
    memset(value, 'X', args->value_size);
    value[args->value_size - 1] = '\0';
    
    while (!atomic_load(&monitor_done)) {
        for (int i = 0; i < args->sets_per_iteration; i++) {
            // Generate unique key for this worker
            snprintf(key, MAX_KEY_SIZE, "worker_%d_key_%d", args->thread_id, local_count);
            
            rc = memcached_set(args->memc, key, strlen(key),
                             value, args->value_size, (time_t)0, (uint32_t)0);
            
            if (rc == MEMCACHED_SUCCESS) {
                atomic_fetch_add(&total_sets, 1);
                local_count++;
            } else {
                atomic_fetch_add(&failed_sets, 1);
            }
        }
        
        // Small sleep to prevent overwhelming the server
        usleep(1000);  // 1ms
    }
    
    free(value);
    printf("[Worker %d] Stopped after %d successful sets\n", args->thread_id, local_count);
    return NULL;
}

// Monitor thread function - monitors the specific probe key
void* monitor_thread(void* arg) {
    monitor_thread_args_t *args = (monitor_thread_args_t*)arg;
    struct timespec now;
    int check_count = 0;
    double current_interval_ms = CHECK_INTERVAL_MS;
    memcached_return_t rc;
    size_t value_length;
    uint32_t flags;
    char *retrieved_value;
    
    printf("[Monitor] Monitoring probe key '%s' (key_size=%zu, value_size=%zu)\n",
           args->probe_key, args->key_size, args->value_size);
    
    while (1) {
        usleep((useconds_t)(current_interval_ms * 1000));
        
        // Check if key exists
        retrieved_value = memcached_get(args->memc, args->probe_key, strlen(args->probe_key),
                                       &value_length, &flags, &rc);
        check_count++;
        
        clock_gettime(CLOCK_REALTIME, &now);
        double elapsed = time_diff_ms(&args->insert_time, &now);
        
        if (rc == MEMCACHED_SUCCESS) {
            free(retrieved_value);
            
            // Check if timeout reached
            if (elapsed >= MONITOR_TIMEOUT_MS) {
                args->residence_time_ms = elapsed;
                args->evicted = 0;
                printf("[Monitor] Timeout reached after %.2f ms (%d checks) - key still alive\n",
                       elapsed, check_count);
                atomic_store(&monitor_done, true);
                return NULL;
            }
            
            // Increase check interval
            current_interval_ms *= 1.05;
            
            if (check_count % 10 == 0) {
                int sets = atomic_load(&total_sets);
                printf("[Monitor] Still alive after %.2f ms (%d checks, %d total sets, interval: %.2f ms)\n",
                       elapsed, check_count, sets, current_interval_ms);
            }
        } else if (rc == MEMCACHED_NOTFOUND) {
            // Key was evicted
            args->residence_time_ms = elapsed;
            args->evicted = 1;
            int sets = atomic_load(&total_sets);
            
            printf("[Monitor] Probe key EVICTED after %.2f ms (%d checks, %d total sets, final interval: %.2f ms)\n",
                   args->residence_time_ms, check_count, sets, current_interval_ms);
            
            atomic_store(&monitor_done, true);
            return NULL;
        } else {
            fprintf(stderr, "[Monitor] Error checking key: %s\n",
                    memcached_strerror(args->memc, rc));
            atomic_store(&monitor_done, true);
            return NULL;
        }
    }
    
    return NULL;
}

int main(int argc, char *argv[]) {
    char *host = "localhost";
    int port = 11211;
    size_t key_size = 20;
    size_t value_size = 100;
    int num_workers = 4;
    int sets_per_iteration = 10;
    
    // Parse command line arguments
    if (argc >= 2) host = argv[1];
    if (argc >= 3) port = atoi(argv[2]);
    if (argc >= 4) key_size = atoi(argv[3]);
    if (argc >= 5) value_size = atoi(argv[4]);
    if (argc >= 6) num_workers = atoi(argv[5]);
    if (argc >= 7) sets_per_iteration = atoi(argv[6]);
    
    printf("=== Memcached Slab Class Size Estimation ===\n");
    printf("Server: %s:%d\n", host, port);
    printf("Key size: %zu bytes\n", key_size);
    printf("Value size: %zu bytes\n", value_size);
    printf("Workers: %d\n", num_workers);
    printf("Sets per iteration: %d\n\n", sets_per_iteration);
    
    // Create main connection to insert probe key
    memcached_st *memc = memcached_create(NULL);
    if (!memc) {
        fprintf(stderr, "Failed to create memcached object\n");
        return 1;
    }
    
    memcached_return_t rc;
    memcached_server_st *servers = memcached_server_list_append(NULL, host, port, &rc);
    rc = memcached_server_push(memc, servers);
    memcached_server_list_free(servers);
    
    if (rc != MEMCACHED_SUCCESS) {
        fprintf(stderr, "Failed to connect: %s\n", memcached_strerror(memc, rc));
        memcached_free(memc);
        return 1;
    }
    
    printf("Connected successfully!\n\n");
    
    // Insert probe key
    monitor_thread_args_t monitor_args;
    snprintf(monitor_args.probe_key, MAX_KEY_SIZE, "PROBE_KEY_%ld", (long)time(NULL));
    monitor_args.key_size = key_size;
    monitor_args.value_size = value_size;
    monitor_args.host = host;
    monitor_args.port = port;
    monitor_args.evicted = 0;
    monitor_args.residence_time_ms = 0.0;
    
    // Create probe value
    char *probe_value = malloc(value_size);
    if (!probe_value) {
        fprintf(stderr, "Failed to allocate probe value\n");
        memcached_free(memc);
        return 1;
    }
    memset(probe_value, 'P', value_size);
    probe_value[value_size - 1] = '\0';
    
    // Insert probe key
    rc = memcached_set(memc, monitor_args.probe_key, strlen(monitor_args.probe_key),
                       probe_value, value_size, (time_t)0, (uint32_t)0);
    
    if (rc != MEMCACHED_SUCCESS) {
        fprintf(stderr, "Failed to insert probe key: %s\n", memcached_strerror(memc, rc));
        free(probe_value);
        memcached_free(memc);
        return 1;
    }
    
    clock_gettime(CLOCK_REALTIME, &monitor_args.insert_time);
    free(probe_value);
    
    printf("Inserted probe key '%s'\n\n", monitor_args.probe_key);
    
    // Create monitor connection
    monitor_args.memc = memcached_clone(NULL, memc);
    
    // Create worker threads
    pthread_t *worker_threads = malloc(num_workers * sizeof(pthread_t));
    worker_thread_args_t *worker_args = malloc(num_workers * sizeof(worker_thread_args_t));
    
    printf("=== Starting Worker Threads ===\n");
    for (int i = 0; i < num_workers; i++) {
        worker_args[i].thread_id = i;
        worker_args[i].host = host;
        worker_args[i].port = port;
        worker_args[i].key_size = key_size;
        worker_args[i].value_size = value_size;
        worker_args[i].sets_per_iteration = sets_per_iteration;
        worker_args[i].memc = memcached_clone(NULL, memc);
        
        if (pthread_create(&worker_threads[i], NULL, worker_thread, &worker_args[i]) != 0) {
            fprintf(stderr, "Failed to create worker thread %d\n", i);
        }
    }
    
    // Start monitor thread
    pthread_t monitor_tid;
    printf("\n=== Starting Monitor Thread ===\n");
    pthread_create(&monitor_tid, NULL, monitor_thread, &monitor_args);
    
    // Wait for monitor to finish
    pthread_join(monitor_tid, NULL);
    
    // Signal workers to stop and wait for them
    printf("\n=== Stopping Worker Threads ===\n");
    atomic_store(&monitor_done, true);
    
    for (int i = 0; i < num_workers; i++) {
        pthread_join(worker_threads[i], NULL);
        memcached_free(worker_args[i].memc);
    }
    
    // Print results
    printf("\n=== Results ===\n");
    printf("Probe key: %s\n", monitor_args.probe_key);
    printf("Status: %s\n", monitor_args.evicted ? "EVICTED" : "STILL ALIVE");
    printf("Residence time: %.2f ms\n", monitor_args.residence_time_ms);
    printf("Total successful sets: %d\n", atomic_load(&total_sets));
    printf("Failed sets: %d\n", atomic_load(&failed_sets));
    
    if (monitor_args.evicted) {
        printf("\nEstimated items in slab class before eviction: ~%d\n", atomic_load(&total_sets));
    }
    
    // Cleanup
    free(worker_threads);
    free(worker_args);
    memcached_free(monitor_args.memc);
    memcached_free(memc);
    
    return 0;
}
