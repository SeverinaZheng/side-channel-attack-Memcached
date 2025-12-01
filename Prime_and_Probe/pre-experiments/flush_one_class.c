/*
 * flush_one_class.c
 * 
 * Tests memcached cache eviction by inserting a detection key-value pair,
 * then filling the slab class with additional pairs until the detection
 * key is evicted (flushed from cache).
 * 
 * WORKFLOW:
 *   1. Insert a detection key-value pair into memcached
 *   2. Insert INITIAL_FLUSH_SIZE random key-value pairs (same slab class)
 *   3. Test if detection key is still present
 *   4. If still present, grow flush size by 1.02x and repeat
 *   5. Continue until detection key is evicted
 *   6. Report total number of insertions needed to cause eviction
 * 
 * USAGE:
 *   ./flush_one_class <key_size> <value_size>
 * 
 * PARAMETERS:
 *   key_size      - Size of keys in bytes (1-250)
 *   value_size    - Size of values in bytes (1-1048576)
 * 
 * EXAMPLES:
 *   ./flush_one_class 20 100
 *   ./flush_one_class 30 512
 *   ./flush_one_class 50 1024
 * 
 * COMPILATION:
 *   gcc -Wall -o flush_one_class flush_one_class.c -lmemcached -lrt
 * 
 * OUTPUT:
 *   - Reports progress after each flush attempt
 *   - Final statistics on eviction behavior
 */

#define _POSIX_C_SOURCE 199309L
#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <signal.h>
#include <libmemcached/memcached.h>

#define MAX_KEY_SIZE 250
#define MAX_VALUE_SIZE 1024 * 1024  // 1MB
#define DETECTION_KEY_PREFIX "DETECT_KEY_"
#define INITIAL_FLUSH_SIZE 100      // Initial number of KV pairs to insert
#define GROWTH_FACTOR 1.02          // Multiply flush size by this on each failure
#define DEFAULT_HOST "localhost"
#define DEFAULT_PORT 11211

volatile sig_atomic_t keep_running = 1;

void signal_handler(int signum) {
    keep_running = 0;
    printf("\n[INTERRUPTED] Stopping test...\n");
}

// Generate random alphanumeric string
static void generate_random_string(char *str, size_t length) {
    static const char charset[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    for (size_t i = 0; i < length - 1; i++) {
        str[i] = charset[rand() % (sizeof(charset) - 1)];
    }
    str[length - 1] = '\0';
}

// Generate detection key with specified size
static void generate_detection_key(char *key, size_t key_size) {
    size_t prefix_len = strlen(DETECTION_KEY_PREFIX);
    
    if (key_size <= prefix_len) {
        strncpy(key, DETECTION_KEY_PREFIX, key_size);
        key[key_size] = '\0';
    } else {
        snprintf(key, key_size + 1, "%s%ld", DETECTION_KEY_PREFIX, (long)time(NULL));
        size_t current_len = strlen(key);
        if (current_len < key_size) {
            memset(key + current_len, 'X', key_size - current_len);
            key[key_size] = '\0';
        }
    }
}

// Test if detection key exists in cache
// Returns: 1 if present, 0 if evicted, -1 on error
static int is_detection_key_present(memcached_st *memc, const char *detection_key, size_t key_len) {
    memcached_return_t rc;
    size_t value_length;
    uint32_t flags;
    
    char *retrieved_value = memcached_get(memc, detection_key, key_len,
                                         &value_length, &flags, &rc);
    
    if (rc == MEMCACHED_SUCCESS) {
        free(retrieved_value);
        return 1;
    } else if (rc == MEMCACHED_NOTFOUND) {
        return 0;
    } else {
        fprintf(stderr, "Error checking key: %s\n", memcached_strerror(memc, rc));
        return -1;
    }
}

// Insert multiple random key-value pairs
// Returns: number of successful insertions, -1 on error
static int insert_flush_batch(memcached_st *memc, size_t key_size, size_t value_size, int count) {
    char *key = malloc(key_size + 1);
    char *value = malloc(value_size);
    
    if (!key || !value) {
        fprintf(stderr, "Memory allocation failed\n");
        free(key);
        free(value);
        return -1;
    }
    
    int successful = 0;
    
    for (int i = 0; i < count && keep_running; i++) {
        generate_random_string(key, key_size + 1);
        generate_random_string(value, value_size);
        
        memcached_return_t rc = memcached_set(memc, key, key_size, value, value_size,
                                             (time_t)0, (uint32_t)0);
        
        if (rc == MEMCACHED_SUCCESS) {
            successful++;
        }
    }
    
    free(key);
    free(value);
    
    return successful;
}

int main(int argc, char *argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s <key_size> <value_size>\n", argv[0]);
        fprintf(stderr, "\nExamples:\n");
        fprintf(stderr, "  %s 20 100\n", argv[0]);
        fprintf(stderr, "  %s 30 512\n", argv[0]);
        return 1;
    }
    
    size_t key_size = atoi(argv[1]);
    size_t value_size = atoi(argv[2]);
    
    if (key_size == 0 || key_size > MAX_KEY_SIZE) {
        fprintf(stderr, "Invalid key size. Must be between 1 and %d\n", MAX_KEY_SIZE);
        return 1;
    }
    
    if (value_size == 0 || value_size > MAX_VALUE_SIZE) {
        fprintf(stderr, "Invalid value size. Must be between 1 and %d\n", MAX_VALUE_SIZE);
        return 1;
    }
    
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    srand(time(NULL));
    
    printf("=== Memcached Flush Test ===\n");
    printf("Server: %s:%d\n", DEFAULT_HOST, DEFAULT_PORT);
    printf("Key size: %zu bytes\n", key_size);
    printf("Value size: %zu bytes\n", value_size);
    printf("Initial flush size: %d pairs\n", INITIAL_FLUSH_SIZE);
    printf("Growth factor: %.2f\n\n", GROWTH_FACTOR);
    
    memcached_st *memc = memcached_create(NULL);
    if (!memc) {
        fprintf(stderr, "Failed to create memcached object\n");
        return 1;
    }
    
    memcached_return_t rc;
    memcached_server_st *servers = memcached_server_list_append(NULL, DEFAULT_HOST, DEFAULT_PORT, &rc);
    rc = memcached_server_push(memc, servers);
    memcached_server_list_free(servers);
    
    if (rc != MEMCACHED_SUCCESS) {
        fprintf(stderr, "Failed to connect: %s\n", memcached_strerror(memc, rc));
        memcached_free(memc);
        return 1;
    }
    
    printf("Connected!\n\n");
    
    // Step 1: Insert detection key
    char *detection_key = malloc(key_size + 1);
    char *detection_value = malloc(value_size);
    
    if (!detection_key || !detection_value) {
        fprintf(stderr, "Memory allocation failed\n");
        free(detection_key);
        free(detection_value);
        memcached_free(memc);
        return 1;
    }
    
    generate_detection_key(detection_key, key_size);
    memset(detection_value, 'D', value_size - 1);
    detection_value[value_size - 1] = '\0';
    
    printf("[1] Inserting detection key...\n");
    printf("    Key: %.*s%s\n", 
           key_size < 40 ? (int)key_size : 40, detection_key,
           key_size > 40 ? "..." : "");
    
    rc = memcached_set(memc, detection_key, key_size, detection_value, value_size,
                      (time_t)0, (uint32_t)0);
    
    if (rc != MEMCACHED_SUCCESS) {
        fprintf(stderr, "Failed to insert detection key: %s\n", memcached_strerror(memc, rc));
        free(detection_key);
        free(detection_value);
        memcached_free(memc);
        return 1;
    }
    
    printf("    ✓ Inserted\n\n");
    
    if (is_detection_key_present(memc, detection_key, key_size) != 1) {
        fprintf(stderr, "Verification failed\n");
        free(detection_key);
        free(detection_value);
        memcached_free(memc);
        return 1;
    }
    
    printf("[2] Flushing with random pairs until eviction...\n\n");
    
    // Step 2: Flush with adaptive batch size until eviction
    int attempt = 0;
    int total_insertions = 0;
    int evicted = 0;
    double current_flush_size = INITIAL_FLUSH_SIZE;
    
    struct timespec start_time, current_time;
    clock_gettime(CLOCK_REALTIME, &start_time);
    
    while (keep_running) {
        attempt++;
        int flush_count = (int)current_flush_size;
        
        printf("Attempt %d: Flushing %d pairs...", attempt, flush_count);
        fflush(stdout);
        
        int successful = insert_flush_batch(memc, key_size, value_size, flush_count);
        if (successful < 0) {
            fprintf(stderr, "\nInsertion error\n");
            break;
        }
        
        total_insertions += successful;
        
        // Check if detection key is still present
        int present = is_detection_key_present(memc, detection_key, key_size);
        
        if (present == 0) {
            printf(" ✗ EVICTED\n");
            evicted = 1;
            break;
        } else if (present == 1) {
            printf(" ✓ Still present (total: %d)\n", total_insertions);
            current_flush_size *= GROWTH_FACTOR;
        } else {
            fprintf(stderr, "\nCheck error\n");
            break;
        }
    }
    
    clock_gettime(CLOCK_REALTIME, &current_time);
    double elapsed_sec = (current_time.tv_sec - start_time.tv_sec) + 
                        (current_time.tv_nsec - start_time.tv_nsec) / 1e9;
    
    printf("\n=== Results ===\n");
    printf("Attempts: %d\n", attempt);
    printf("Total insertions: %d\n", total_insertions);
    printf("Time: %.2f seconds\n", elapsed_sec);
    printf("Rate: %.1f ops/sec\n", total_insertions / elapsed_sec);
    
    if (evicted) {
        printf("\n✓ Detection key evicted after %d insertions\n", total_insertions);
        printf("  Approximate slab class capacity: ~%d items\n", total_insertions);
    } else if (!keep_running) {
        printf("\n⚠ Interrupted - detection key NOT evicted\n");
    } else {
        printf("\n⚠ Detection key NOT evicted\n");
    }
    
    // Cleanup
    free(detection_key);
    free(detection_value);
    memcached_free(memc);
    
    return evicted ? 0 : 1;
}
