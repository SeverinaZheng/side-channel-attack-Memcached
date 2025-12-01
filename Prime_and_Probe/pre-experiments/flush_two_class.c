/*
 * flush_two_class.c
 * 
 * Tests memcached cache eviction by inserting a detection key for the user-specified
 * slab class, then filling BOTH that class AND a hardcoded 128/128 class until the
 * detection key is evicted.
 * 
 * WORKFLOW:
 *   1. Insert detection key for user-specified class only
 *   2. Insert INITIAL_FLUSH_SIZE random pairs for BOTH classes (user + 128/128)
 *   3. Test if detection key is still present
 *   4. If still present, grow flush size by 1.02x and repeat
 *   5. Continue until detection key is evicted
 *   6. Report total number of insertions needed to cause eviction
 * 
 * USAGE:
 *   ./flush_two_class <key_size> <value_size>
 * 
 * PARAMETERS:
 *   key_size      - Size of keys in bytes for test class (1-250)
 *   value_size    - Size of values in bytes for test class (1-1048576)
 *   Note: 128/128 class is flushed in parallel but not tested
 * 
 * EXAMPLES:
 *   ./flush_two_class 128 30
 * 
 * COMPILATION:
 *   gcc -Wall -o flush_two_class flush_two_class.c -lmemcached -lrt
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
#define HARDCODED_KEY_SIZE 128      // Second class key size (for flushing only)
#define HARDCODED_VALUE_SIZE 128    // Second class value size (for flushing only)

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

// Generate detection key with specified size and prefix
static void generate_detection_key_with_prefix(char *key, size_t key_size, const char *prefix) {
    size_t prefix_len = strlen(prefix);
    
    if (key_size <= prefix_len) {
        strncpy(key, prefix, key_size);
        key[key_size] = '\0';
    } else {
        snprintf(key, key_size + 1, "%s%ld", prefix, (long)time(NULL));
        size_t current_len = strlen(key);
        if (current_len < key_size) {
            memset(key + current_len, 'X', key_size - current_len);
            key[key_size] = '\0';
        }
    }
}

static void generate_detection_key(char *key, size_t key_size) {
    generate_detection_key_with_prefix(key, key_size, DETECTION_KEY_PREFIX);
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
    
    printf("=== Memcached Two-Class Flush Test ===\n");
    printf("Server: %s:%d\n", DEFAULT_HOST, DEFAULT_PORT);
    printf("Test class: key=%zu bytes, value=%zu bytes (with detection key)\n", key_size, value_size);
    printf("Flush class: key=%d bytes, value=%d bytes (no detection key)\n", 
           HARDCODED_KEY_SIZE, HARDCODED_VALUE_SIZE);
    printf("Initial flush size: %d pairs per class\n", INITIAL_FLUSH_SIZE);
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
    
    // Step 1: Insert detection key for test class only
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
    
    printf("[1] Inserting detection key for test class...\n");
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
    
    printf("[2] Flushing both classes (test + 128/128) until test key evicted...\n\n");
    
    // Step 2: Flush both classes with adaptive batch size until test key evicted
    int attempt = 0;
    int total_insertions_test = 0;
    int total_insertions_flush = 0;
    int evicted = 0;
    double current_flush_size = INITIAL_FLUSH_SIZE;
    
    struct timespec start_time, current_time;
    clock_gettime(CLOCK_REALTIME, &start_time);
    
    while (keep_running && !evicted) {
        attempt++;
        int flush_count = (int)current_flush_size;
        
        printf("Attempt %d: Flushing %d pairs per class... ", attempt, flush_count);
        fflush(stdout);
        
        // Flush test class (user-specified)
        int successful_test = insert_flush_batch(memc, key_size, value_size, flush_count);
        if (successful_test < 0) {
            fprintf(stderr, "\nTest class insertion error\n");
            break;
        }
        total_insertions_test += successful_test;
        
        // Flush hardcoded 128/128 class
        int successful_flush = insert_flush_batch(memc, HARDCODED_KEY_SIZE, HARDCODED_VALUE_SIZE, flush_count);
        if (successful_flush < 0) {
            fprintf(stderr, "\nFlush class insertion error\n");
            break;
        }
        total_insertions_flush += successful_flush;
        
        // Check if test detection key is still present
        int present = is_detection_key_present(memc, detection_key, key_size);
        
        if (present == 0) {
            printf("✗ EVICTED\n");
            evicted = 1;
            break;
        } else if (present == 1) {
            printf("✓ Test:%d, Flush:%d\n", total_insertions_test, total_insertions_flush);
            current_flush_size *= GROWTH_FACTOR;
        } else {
            fprintf(stderr, "\nCheck error\n");
            break;
        }
    }
    
    clock_gettime(CLOCK_REALTIME, &current_time);
    double elapsed_sec = (current_time.tv_sec - start_time.tv_sec) + 
                        (current_time.tv_nsec - start_time.tv_nsec) / 1e9;
    
    int total_insertions = total_insertions_test + total_insertions_flush;
    
    printf("\n=== Results ===\n");
    printf("Attempts: %d\n", attempt);
    printf("Total insertions: %d\n", total_insertions);
    printf("  Test class (%zu/%zu bytes): %d insertions\n", 
           key_size, value_size, total_insertions_test);
    printf("  Flush class (%d/%d bytes): %d insertions\n", 
           HARDCODED_KEY_SIZE, HARDCODED_VALUE_SIZE, total_insertions_flush);
    printf("Time: %.2f seconds\n", elapsed_sec);
    printf("Rate: %.1f ops/sec\n", total_insertions / elapsed_sec);
    
    if (evicted) {
        printf("\n✓ Test key evicted after %d insertions to its class\n", total_insertions_test);
        printf("  Approximate test class capacity: ~%d items\n", total_insertions_test);
    } else if (!keep_running) {
        printf("\n⚠ Interrupted - test key NOT evicted\n");
    } else {
        printf("\n⚠ Test key NOT evicted\n");
    }
    
    // Cleanup
    free(detection_key);
    free(detection_value);
    memcached_free(memc);
    
    return evicted ? 0 : 1;
}
