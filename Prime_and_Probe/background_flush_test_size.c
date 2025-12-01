/*
 * background_flush_test_size.c
 * 
 * Multi-threaded cache pressure test with targeted reads on memcached.
 * Creates insert threads for two different value sizes (compare and target),
 * and a dedicated read thread that repeatedly accesses a fixed set of keys
 * with the target value size.
 * 
 * WORKFLOW:
 *   1. Generate TEST_KEY_COUNT target key names
 *   2. Create two insert threads (one for COMPARE_VALUE_SIZE, one for TARGET_VALUE_SIZE)
 *   3. TARGET_VALUE_SIZE thread first inserts all target keys into cache
 *   4. Create one read thread that waits for target keys, then repeatedly reads them
 *   5. All threads run concurrently until timeout is reached
 * 
 * USAGE:
 *   ./background_flush_test_size <timeout_seconds> [host] [port]
 * 
 * PARAMETERS:
 *   timeout_seconds - How long to run the test (in seconds)
 *   host            - Memcached server hostname (default: localhost)
 *   port            - Memcached server port (default: 11211)
 * 
 * CONFIGURATION (MACROS):
 *   KEY_SIZE            - Size of keys in bytes
 *   COMPARE_VALUE_SIZE  - Value size for comparison/noise thread
 *   TARGET_VALUE_SIZE   - Value size for target keys being monitored
 *   TEST_KEY_COUNT      - Number of target keys to repeatedly read (10000)
 * 
 * EXAMPLES:
 *   ./background_flush_test_size 60
 *   ./background_flush_test_size 120 localhost 11211
 * 
 * OUTPUT:
 *   - Console reports of insert and read activity
 * 
 * COMPILATION:
 *   gcc -Wall -o background_flush_test_size background_flush_test_size.c -lmemcached -lrt -lpthread
 */

#define _POSIX_C_SOURCE 199309L
#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <signal.h>
#include <pthread.h>
#include <libmemcached/memcached.h>

// ==================== CONFIGURATION ====================
#define KEY_SIZE 16                  // Size of keys in bytes
#define COMPARE_VALUE_SIZE 51        // Value size for comparison/noise thread
#define TARGET_VALUE_SIZE 50         // Value size for target keys
#define TEST_KEY_COUNT 10000         // Number of target keys to repeatedly read
// =======================================================

#define MAX_KEY_SIZE 250
#define MAX_VALUE_SIZE 1024 * 1024  // 1MB
#define INSERTS_PER_BATCH 1000       // Number of inserts per batch
#define READS_PER_BATCH 100          // Number of reads per batch for read thread

volatile sig_atomic_t keep_running = 1;
static double end_time_global = 0;

// Shared array to store target keys for repeated reading
static char **target_keys = NULL;

// Flag to indicate target keys have been inserted
volatile sig_atomic_t target_keys_ready = 0;

// Thread arguments structure for insert threads
typedef struct {
    char *host;
    int port;
    size_t value_size;
    int thread_id;
    int insert_target_keys;  // 1 if this thread should insert target keys first
} insert_thread_args_t;

// Thread arguments structure for read thread
typedef struct {
    char *host;
    int port;
} read_thread_args_t;

void signal_handler(int signum) {
    keep_running = 0;
}

// Get current time in seconds (double precision)
double get_time_sec() {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

// Generate random alphanumeric string (thread-safe with seed parameter)
static void generate_random_string(char *str, size_t length, unsigned int *seed) {
    static const char charset[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    for (size_t i = 0; i < length - 1; i++) {
        str[i] = charset[rand_r(seed) % (sizeof(charset) - 1)];
    }
    str[length - 1] = '\0';
}

// Thread function for inserting random key-value pairs
void* insert_thread(void *arg) {
    insert_thread_args_t *args = (insert_thread_args_t *)arg;
    unsigned int seed = time(NULL) ^ (args->thread_id << 16);
    
    // Create memcached connection for this thread
    memcached_st *memc = memcached_create(NULL);
    if (!memc) {
        return NULL;
    }
    
    memcached_return_t rc;
    memcached_server_st *servers = memcached_server_list_append(NULL, args->host, args->port, &rc);
    rc = memcached_server_push(memc, servers);
    memcached_server_list_free(servers);
    
    if (rc != MEMCACHED_SUCCESS) {
        memcached_free(memc);
        return NULL;
    }
    
    // Allocate buffers
    char *key = malloc(KEY_SIZE + 1);
    char *value = malloc(args->value_size);
    
    if (!key || !value) {
        free(key);
        free(value);
        memcached_free(memc);
        return NULL;
    }
    
    int total_inserts = 0;
    
    printf("Thread %d: Starting inserts with value size %zu\n", args->thread_id, args->value_size);
    
    // If this thread should insert target keys first, do it now
    if (args->insert_target_keys) {
        printf("Thread %d: Inserting %d target keys with value size %zu...\n", 
               args->thread_id, TEST_KEY_COUNT, args->value_size);
        
        int populated = 0;
        for (int i = 0; i < TEST_KEY_COUNT && keep_running; i++) {
            generate_random_string(value, args->value_size, &seed);
            
            rc = memcached_set(memc, target_keys[i], KEY_SIZE, value, args->value_size,
                              (time_t)0, (uint32_t)0);
            
            if (rc == MEMCACHED_SUCCESS) {
                populated++;
            }
            
            if ((i + 1) % 1000 == 0) {
                printf("  Thread %d: Inserted %d / %d target keys\n", args->thread_id, i + 1, TEST_KEY_COUNT);
            }
        }
        
        printf("Thread %d: Successfully inserted %d / %d target keys\n", 
               args->thread_id, populated, TEST_KEY_COUNT);
        
        if (populated > 0) {
            printf("Thread %d: Sample key format: '%s' (length: %zu)\n", 
                   args->thread_id, target_keys[0], strlen(target_keys[0]));
        }
        
        // Signal that target keys are ready for reading
        target_keys_ready = 1;
        printf("Thread %d: Target keys are now ready for reading\n\n", args->thread_id);
    }
    
    // Insert loop until timeout
    while (keep_running && get_time_sec() < end_time_global) {
        int successful = 0;
        
        for (int i = 0; i < INSERTS_PER_BATCH && keep_running && get_time_sec() < end_time_global; i++) {
            generate_random_string(key, KEY_SIZE + 1, &seed);
            generate_random_string(value, args->value_size, &seed);
            
            rc = memcached_set(memc, key, KEY_SIZE, value, args->value_size,
                              (time_t)0, (uint32_t)0);
            
            if (rc == MEMCACHED_SUCCESS) {
                successful++;
            }
        }
        
        total_inserts += successful;
    }
    
    printf("Thread %d: Completed %d random inserts with value size %zu\n", 
           args->thread_id, total_inserts, args->value_size);
    
    // Cleanup
    free(key);
    free(value);
    memcached_free(memc);
    
    return NULL;
}

// Thread function for repeatedly reading target keys
void* read_thread(void *arg) {
    read_thread_args_t *args = (read_thread_args_t *)arg;
    
    // Create memcached connection for this thread
    memcached_st *memc = memcached_create(NULL);
    if (!memc) {
        fprintf(stderr, "Read thread: Failed to create memcached connection\n");
        return NULL;
    }
    
    memcached_return_t rc;
    memcached_server_st *servers = memcached_server_list_append(NULL, args->host, args->port, &rc);
    rc = memcached_server_push(memc, servers);
    memcached_server_list_free(servers);
    
    if (rc != MEMCACHED_SUCCESS) {
        fprintf(stderr, "Read thread: Failed to connect to server\n");
        memcached_free(memc);
        return NULL;
    }
    
    int total_reads = 0;
    int successful_reads = 0;
    
    printf("Read thread: Waiting for target keys to be inserted...\n");
    
    // Wait for target keys to be ready
    while (!target_keys_ready && keep_running && get_time_sec() < end_time_global) {
        usleep(10000); // Sleep for 10ms
    }
    
    if (!target_keys_ready) {
        fprintf(stderr, "Read thread: Target keys were not ready before timeout\n");
        memcached_free(memc);
        return NULL;
    }
    
    printf("Read thread: Target keys ready, starting repeated reads of %d target keys\n", TEST_KEY_COUNT);
    printf("Read thread: Sample key to read: '%s' (length: %zu)\n", target_keys[0], strlen(target_keys[0]));
    
    // Read loop until timeout
    while (keep_running && get_time_sec() < end_time_global) {
        for (int i = 0; i < READS_PER_BATCH && keep_running && get_time_sec() < end_time_global; i++) {
            // Cycle through target keys
            int key_index = total_reads % TEST_KEY_COUNT;
            
            size_t value_length;
            uint32_t flags;
            char *retrieved_value = memcached_get(memc, target_keys[key_index], KEY_SIZE,
                                                  &value_length, &flags, &rc);
            
            total_reads++;
            
            if (retrieved_value) {
                successful_reads++;
                free(retrieved_value);
            } else if (total_reads <= 10) {
                // Debug first few failures
                printf("Read thread: Failed to retrieve key '%s' (index %d), rc=%s\n", 
                       target_keys[key_index], key_index, memcached_strerror(memc, rc));
            }
        }
        
    
    }
    
    printf("Read thread: Completed %d reads (%d successful, %.1f%% hit rate)\n", 
           total_reads, successful_reads, 100.0 * successful_reads / total_reads);
    
    // Cleanup
    memcached_free(memc);
    
    return NULL;
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <timeout_seconds> [host] [port]\n", argv[0]);
        fprintf(stderr, "\nExamples:\n");
        fprintf(stderr, "  %s 60\n", argv[0]);
        fprintf(stderr, "  %s 120 localhost 11211\n", argv[0]);
        return 1;
    }
    
    int timeout_seconds = atoi(argv[1]);
    char *host = (argc >= 3) ? argv[2] : "localhost";
    int port = (argc >= 4) ? atoi(argv[3]) : 11211;
    
    // Validate timeout
    if (timeout_seconds <= 0) {
        fprintf(stderr, "Invalid timeout. Must be a positive integer.\n");
        return 1;
    }
    
    // Setup signal handler
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    printf("=== Configuration ===\n");
    printf("Key size: %d bytes\n", KEY_SIZE);
    printf("Compare value size: %d bytes\n", COMPARE_VALUE_SIZE);
    printf("Target value size: %d bytes\n", TARGET_VALUE_SIZE);
    printf("Test key count: %d\n", TEST_KEY_COUNT);
    printf("Timeout: %d seconds\n", timeout_seconds);
    printf("====================\n\n");
    
    // Step 1: Allocate memory for target keys
    printf("Step 1: Allocating memory for %d target keys...\n", TEST_KEY_COUNT);
    target_keys = malloc(TEST_KEY_COUNT * sizeof(char*));
    if (!target_keys) {
        fprintf(stderr, "Failed to allocate memory for target keys\n");
        return 1;
    }
    
    for (int i = 0; i < TEST_KEY_COUNT; i++) {
        target_keys[i] = malloc(KEY_SIZE + 1);
        if (!target_keys[i]) {
            fprintf(stderr, "Failed to allocate memory for key %d\n", i);
            // Cleanup already allocated keys
            for (int j = 0; j < i; j++) {
                free(target_keys[j]);
            }
            free(target_keys);
            return 1;
        }
    }
    
    // Step 2: Generate target key names (will be inserted by insert thread)
    printf("Step 2: Generating %d target key names...\n", TEST_KEY_COUNT);
    for (int i = 0; i < TEST_KEY_COUNT; i++) {
        // Generate unique key with prefix - pad to exactly KEY_SIZE bytes
        snprintf(target_keys[i], KEY_SIZE + 1, "tgt_%011d", i);
        // Ensure the key is exactly KEY_SIZE characters (null terminated at KEY_SIZE+1)
        int len = strlen(target_keys[i]);
        if (len < KEY_SIZE) {
            // Pad with 'x' to reach KEY_SIZE
            memset(target_keys[i] + len, 'x', KEY_SIZE - len);
            target_keys[i][KEY_SIZE] = '\0';
        }
    }
    printf("Generated %d target key names (each %d bytes)\n\n", TEST_KEY_COUNT, KEY_SIZE);
    
    // Step 3: Start timing and create threads
    printf("Step 3: Starting insert and read threads...\n");
    double start_time = get_time_sec();
    end_time_global = start_time + timeout_seconds;
    
    // Create 3 threads: 2 insert threads (compare and target) + 1 read thread
    pthread_t threads[3];
    insert_thread_args_t insert_args[2];
    read_thread_args_t read_args;
    
    // Thread 0: Insert with COMPARE_VALUE_SIZE
    insert_args[0].host = host;
    insert_args[0].port = port;
    insert_args[0].value_size = COMPARE_VALUE_SIZE;
    insert_args[0].thread_id = 0;
    insert_args[0].insert_target_keys = 0;  // Don't insert target keys
    
    // Thread 1: Insert with TARGET_VALUE_SIZE and pre-populate target keys
    insert_args[1].host = host;
    insert_args[1].port = port;
    insert_args[1].value_size = TARGET_VALUE_SIZE;
    insert_args[1].thread_id = 1;
    insert_args[1].insert_target_keys = 1;  // This thread inserts target keys first
    
    // Thread 2: Read target keys
    read_args.host = host;
    read_args.port = port;
    
    // Create insert threads
    if (pthread_create(&threads[0], NULL, insert_thread, &insert_args[0]) != 0) {
        fprintf(stderr, "Failed to create insert thread 0\n");
        goto cleanup_keys;
    }
    
    if (pthread_create(&threads[1], NULL, insert_thread, &insert_args[1]) != 0) {
        fprintf(stderr, "Failed to create insert thread 1\n");
        keep_running = 0;
        pthread_join(threads[0], NULL);
        goto cleanup_keys;
    }
    
    // Create read thread
    if (pthread_create(&threads[2], NULL, read_thread, &read_args) != 0) {
        fprintf(stderr, "Failed to create read thread\n");
        keep_running = 0;
        pthread_join(threads[0], NULL);
        pthread_join(threads[1], NULL);
        goto cleanup_keys;
    }
    
    printf("All threads started successfully\n\n");
    
    // Wait for all threads to complete
    for (int i = 0; i < 3; i++) {
        pthread_join(threads[i], NULL);
    }
    
    printf("\nAll threads completed\n");
    
    // Cleanup
cleanup_keys:
    for (int i = 0; i < TEST_KEY_COUNT; i++) {
        free(target_keys[i]);
    }
    free(target_keys);
    
    return 0;
}
