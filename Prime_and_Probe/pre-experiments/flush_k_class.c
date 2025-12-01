/*
 * flush_k_class.c
 * 
 * Tests memcached cache eviction by inserting a detection key for the target class,
 * then flushing k+1 classes (target + k additional classes) until detection key evicted.
 * 
 * Additional classes have value sizes: value_size + 20*j where j = 1, 2, ..., k
 * 
 * USAGE:
 *   ./flush_k_class <key_size> <value_size> <k>
 * 
 * PARAMETERS:
 *   key_size      - Size of keys for all classes (1-250)
 *   value_size    - Size of values for target class (1-1048576)
 *   k             - Number of additional classes to flush (0-50)
 * 
 * EXAMPLES:
 *   ./flush_k_class 128 100 3   # Flush 4 classes: 100, 120, 140, 160 bytes
 *   ./flush_k_class 20 50 5     # Flush 6 classes: 50, 70, 90, 110, 130, 150 bytes
 * 
 * COMPILATION:
 *   gcc -Wall -o flush_k_class flush_k_class.c -lmemcached -lrt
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
#define MAX_VALUE_SIZE 1024 * 1024
#define MAX_CLASSES 51
#define DETECTION_KEY_PREFIX "DETECT_KEY_"
#define INITIAL_FLUSH_SIZE 1000
#define GROWTH_FACTOR 2.0
#define DEFAULT_HOST "localhost"
#define DEFAULT_PORT 11211
#define VALUE_SIZE_INCREMENT 100

volatile sig_atomic_t keep_running = 1;

void signal_handler(int signum) {
    keep_running = 0;
    printf("\n[INTERRUPTED] Stopping test...\n");
}

static void generate_random_string(char *str, size_t length) {
    static const char charset[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    for (size_t i = 0; i < length - 1; i++) {
        str[i] = charset[rand() % (sizeof(charset) - 1)];
    }
    str[length - 1] = '\0';
}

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
    if (argc != 4) {
        fprintf(stderr, "Usage: %s <key_size> <value_size> <k>\n", argv[0]);
        fprintf(stderr, "\nExamples:\n");
        fprintf(stderr, "  %s 128 100 3\n", argv[0]);
        fprintf(stderr, "  %s 20 50 5\n", argv[0]);
        return 1;
    }
    
    size_t key_size = atoi(argv[1]);
    size_t value_size = atoi(argv[2]);
    int k = atoi(argv[3]);
    
    if (key_size == 0 || key_size > MAX_KEY_SIZE) {
        fprintf(stderr, "Invalid key size. Must be between 1 and %d\n", MAX_KEY_SIZE);
        return 1;
    }
    
    if (value_size == 0 || value_size > MAX_VALUE_SIZE) {
        fprintf(stderr, "Invalid value size. Must be between 1 and %d\n", MAX_VALUE_SIZE);
        return 1;
    }
    
    if (k < 0 || k >= MAX_CLASSES) {
        fprintf(stderr, "Invalid k. Must be between 0 and %d\n", MAX_CLASSES - 1);
        return 1;
    }
    
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    srand(time(NULL));
    
    printf("=== Memcached K-Class Flush Test ===\n");
    printf("Server: %s:%d\n", DEFAULT_HOST, DEFAULT_PORT);
    printf("Target class: key=%zu bytes, value=%zu bytes\n", key_size, value_size);
    printf("Additional classes (k=%d):\n", k);
    for (int j = 1; j <= k; j++) {
        printf("  Class %d: key=%zu bytes, value=%zu bytes\n", 
               j, key_size, value_size + j * VALUE_SIZE_INCREMENT);
    }
    printf("Total classes to flush: %d\n", k + 1);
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
    
    // Insert detection key for target class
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
    
    printf("[1] Inserting detection key for target class...\n");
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
    
    printf("[2] Flushing %d classes until target key evicted...\n\n", k + 1);
    
    // Arrays to track insertions per class
    int *class_insertions = calloc(k + 1, sizeof(int));
    if (!class_insertions) {
        fprintf(stderr, "Memory allocation failed\n");
        free(detection_key);
        free(detection_value);
        memcached_free(memc);
        return 1;
    }
    
    // Flush all classes until target key evicted
    int attempt = 0;
    int evicted = 0;
    double current_flush_size = INITIAL_FLUSH_SIZE;
    
    struct timespec start_time, current_time;
    clock_gettime(CLOCK_REALTIME, &start_time);
    
    while (keep_running && !evicted) {
        attempt++;
        int flush_count = (int)current_flush_size;
        
        printf("Attempt %d: Flushing %d pairs/class... ", attempt, flush_count);
        fflush(stdout);
        
        // Flush target class (j=0)
        int successful = insert_flush_batch(memc, key_size, value_size, flush_count);
        if (successful < 0) {
            fprintf(stderr, "\nTarget class insertion error\n");
            break;
        }
        class_insertions[0] += successful;
        
        // Flush additional k classes
        for (int j = 1; j <= k; j++) {
            size_t class_value_size = value_size + j * VALUE_SIZE_INCREMENT;
            successful = insert_flush_batch(memc, key_size, class_value_size, flush_count);
            if (successful < 0) {
                fprintf(stderr, "\nClass %d insertion error\n", j);
                break;
            }
            class_insertions[j] += successful;
        }
        
        // Check if target detection key is still present
        int present = is_detection_key_present(memc, detection_key, key_size);
        
        if (present == 0) {
            printf("✗ EVICTED\n");
            evicted = 1;
            break;
        } else if (present == 1) {
            printf("✓ Target:%d", class_insertions[0]);
            for (int j = 1; j <= k && j <= 3; j++) {
                printf(", C%d:%d", j, class_insertions[j]);
            }
            if (k > 3) printf(", ...");
            printf("\n");
            current_flush_size *= GROWTH_FACTOR;
        } else {
            fprintf(stderr, "\nCheck error\n");
            break;
        }
    }
    
    clock_gettime(CLOCK_REALTIME, &current_time);
    double elapsed_sec = (current_time.tv_sec - start_time.tv_sec) + 
                        (current_time.tv_nsec - start_time.tv_nsec) / 1e9;
    
    int total_insertions = 0;
    for (int j = 0; j <= k; j++) {
        total_insertions += class_insertions[j];
    }
    
    printf("\n=== Results ===\n");
    printf("Attempts: %d\n", attempt);
    printf("Total insertions: %d (across %d classes)\n", total_insertions, k + 1);
    printf("Target class (%zu/%zu bytes): %d insertions\n", 
           key_size, value_size, class_insertions[0]);
    for (int j = 1; j <= k; j++) {
        printf("Class %d (%zu/%zu bytes): %d insertions\n", 
               j, key_size, value_size + j * VALUE_SIZE_INCREMENT, class_insertions[j]);
    }
    printf("Time: %.2f seconds\n", elapsed_sec);
    printf("Rate: %.1f ops/sec\n", total_insertions / elapsed_sec);
    
    if (evicted) {
        printf("\n✓ Target key evicted after %d insertions to its class\n", class_insertions[0]);
        printf("  Approximate target class capacity: ~%d items\n", class_insertions[0]);
    } else if (!keep_running) {
        printf("\n⚠ Interrupted - target key NOT evicted\n");
    } else {
        printf("\n⚠ Target key NOT evicted\n");
    }
    
    // Cleanup
    free(class_insertions);
    free(detection_key);
    free(detection_value);
    memcached_free(memc);
    
    return evicted ? 0 : 1;
}
