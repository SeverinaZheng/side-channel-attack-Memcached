/*
 * client_access.c
 * 
 * Mimics client behavior accessing memcached with random timing patterns.
 * Logs all access timestamps to a file.
 * 
 * USAGE:
 *   ./client_access <key_size> <value_size> [duration_sec] [host] [port] [--quiet]
 * 
 * PARAMETERS:
 *   key_size      - Size of the key in bytes (1-250)
 *   value_size    - Size of the value in bytes (1-1048576)
 *   duration_sec  - Duration to run in seconds (default: 60)
 *   host          - Memcached server hostname (default: localhost)
 *   port          - Memcached server port (default: 11211)
 *   --quiet       - Suppress console output except key/value (optional flag)
 * 
 * EXAMPLES:
 *   ./client_access 20 100
 *   ./client_access 30 256 120
 *   ./client_access 20 512 60 192.168.1.100 11211 --quiet
 * 
 * OUTPUT:
 *   - Prints key and value on first access
 *   - Logs timestamps to ./client_access.timestamp
 * 
 * COMPILATION:
 *   gcc -Wall -o client_access client_access.c -lmemcached -lrt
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

// Define reasonable access time range (in milliseconds)
#define MIN_ACCESS_INTERVAL_MS 200   // 1500ms minimum
#define MAX_ACCESS_INTERVAL_MS 800  // 5000ms (5 seconds) maximum

#define TIMESTAMP_FILE "client_access.timestamp"

volatile sig_atomic_t keep_running = 1;
int quiet_mode = 0;  // Global flag for quiet mode

void signal_handler(int signum) {
    keep_running = 0;
}

// Get current timestamp in nanoseconds
long long get_timestamp_ns() {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

// Generate random access interval in milliseconds
int generate_random_interval() {
    return MIN_ACCESS_INTERVAL_MS + 
           (rand() % (MAX_ACCESS_INTERVAL_MS - MIN_ACCESS_INTERVAL_MS + 1));
}

// Generate random alphanumeric string
void generate_random_string(char *str, size_t length, int seed) {
    static const char charset[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    srand(seed);
    for (size_t i = 0; i < length - 1; i++) {
        str[i] = charset[rand() % (sizeof(charset) - 1)];
    }
    str[length - 1] = '\0';
}

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <key_size> <value_size> [duration_sec] [host] [port] [--quiet]\n", argv[0]);
        fprintf(stderr, "\nExample:\n");
        fprintf(stderr, "  %s 20 100 60\n", argv[0]);
        return 1;
    }
    
    // Check for --quiet flag in any position
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--quiet") == 0) {
            quiet_mode = 1;
            break;
        }
    }
    
    size_t key_size = atoi(argv[1]);
    size_t value_size = atoi(argv[2]);
    int duration_sec = (argc >= 4 && strcmp(argv[3], "--quiet") != 0) ? atoi(argv[3]) : 60;
    char *host = (argc >= 5 && strcmp(argv[4], "--quiet") != 0) ? argv[4] : "localhost";
    int port = (argc >= 6 && strcmp(argv[5], "--quiet") != 0) ? atoi(argv[5]) : 11211;
    
    if (key_size == 0 || key_size > MAX_KEY_SIZE) {
        fprintf(stderr, "Invalid key size. Must be between 1 and %d\n", MAX_KEY_SIZE);
        return 1;
    }
    
    if (value_size == 0 || value_size > MAX_VALUE_SIZE) {
        fprintf(stderr, "Invalid value size. Must be between 1 and %d\n", MAX_VALUE_SIZE);
        return 1;
    }
    
    // Setup signal handler
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    if (!quiet_mode) {
        printf("=== Memcached Client Access Simulator ===\n");
        printf("Server: %s:%d\n", host, port);
        printf("Key size: %zu bytes\n", key_size);
        printf("Value size: %zu bytes\n", value_size);
        printf("Duration: %d seconds\n", duration_sec);
        printf("Access interval range: %d-%d ms\n", MIN_ACCESS_INTERVAL_MS, MAX_ACCESS_INTERVAL_MS);
        printf("Timestamp file: %s\n\n", TIMESTAMP_FILE);
    }
    
    // Initialize random seed
    srand(time(NULL));
    
    // Initialize memcached connection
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
    
    if (!quiet_mode) {
        printf("Connected successfully!\n\n");
    }
    
    // Open timestamp log file
    FILE *timestamp_file = fopen(TIMESTAMP_FILE, "w");
    if (!timestamp_file) {
        fprintf(stderr, "Failed to open timestamp file: %s\n", TIMESTAMP_FILE);
        memcached_free(memc);
        return 1;
    }
    
    // Write header to timestamp file
    fprintf(timestamp_file, "# Timestamp(ns), Access#, Operation, Result\n");
    fflush(timestamp_file);
    
    // Generate random key and value (fixed for this session)
    char *key = malloc(key_size + 1);
    char *value = malloc(value_size);
    
    if (!key || !value) {
        fprintf(stderr, "Failed to allocate memory\n");
        free(key);
        free(value);
        fclose(timestamp_file);
        memcached_free(memc);
        return 1;
    }
    
    // Generate key and value with fixed seed for reproducibility
    generate_random_string(key, key_size + 1, 12345);
    generate_random_string(value, value_size, 67890);
    
    // Always print full key and value (even in quiet mode)
    printf("=== Generated Key-Value Pair ===\n");
    printf("Key: %s (length: %zu)\n", key, key_size);
    printf("Value: %s (length: %zu)\n\n", value, value_size);
    
    struct timespec start_time, current_time;
    clock_gettime(CLOCK_REALTIME, &start_time);
    
    int access_count = 0;
    int get_hits = 0;
    int get_misses = 0;
    int put_count = 0;
    
    if (!quiet_mode) {
        printf("Starting client access simulation...\n\n");
    }
    
    while (keep_running) {
        // Check if duration exceeded
        clock_gettime(CLOCK_REALTIME, &current_time);
        double elapsed_sec = (current_time.tv_sec - start_time.tv_sec) + 
                            (current_time.tv_nsec - start_time.tv_nsec) / 1e9;
        
        if (elapsed_sec >= duration_sec) {
            break;
        }
        
        access_count++;
        
        // Try to GET the key
        long long get_timestamp = get_timestamp_ns();
        size_t value_length;
        uint32_t flags;
        char *retrieved_value = memcached_get(memc, key, key_size, 
                                             &value_length, &flags, &rc);
        
        if (rc == MEMCACHED_SUCCESS) {
            // Cache hit
            get_hits++;
            fprintf(timestamp_file, "%lld, %d, GET, HIT\n", get_timestamp, access_count);
            if (!quiet_mode) {
                printf("[Access %d] GET - HIT (elapsed: %.2fs)\n", access_count, elapsed_sec);
            }
            free(retrieved_value);
        } else if (rc == MEMCACHED_NOTFOUND) {
            // Cache miss - need to PUT
            get_misses++;
            fprintf(timestamp_file, "%lld, %d, GET, MISS\n", get_timestamp, access_count);
            if (!quiet_mode) {
                printf("[Access %d] GET - MISS (elapsed: %.2fs)\n", access_count, elapsed_sec);
            }
            
            // PUT the key-value pair back
            long long put_timestamp = get_timestamp_ns();
            rc = memcached_set(memc, key, key_size, value, value_size, 
                             (time_t)0, (uint32_t)0);
            
            if (rc == MEMCACHED_SUCCESS) {
                put_count++;
                fprintf(timestamp_file, "%lld, %d, PUT, SUCCESS\n", put_timestamp, access_count);
                if (!quiet_mode) {
                    printf("[Access %d] PUT - SUCCESS (elapsed: %.2fs)\n", access_count, elapsed_sec);
                }
            } else {
                fprintf(timestamp_file, "%lld, %d, PUT, FAILED\n", put_timestamp, access_count);
                if (!quiet_mode) {
                    printf("[Access %d] PUT - FAILED: %s (elapsed: %.2fs)\n", 
                           access_count, memcached_strerror(memc, rc), elapsed_sec);
                }
            }
        } else {
            fprintf(timestamp_file, "%lld, %d, GET, ERROR\n", get_timestamp, access_count);
            if (!quiet_mode) {
                printf("[Access %d] GET - ERROR: %s (elapsed: %.2fs)\n", 
                       access_count, memcached_strerror(memc, rc), elapsed_sec);
            }
        }
        
        fflush(timestamp_file);
        
        // Wait for next access with random interval
        int interval_ms = generate_random_interval();
        if (!quiet_mode) {
            printf("  -> Next access in %d ms\n\n", interval_ms);
        }
        usleep(interval_ms * 1000);
    }
    
    // Final statistics
    if (!quiet_mode) {
        printf("\n=== Final Statistics ===\n");
        printf("Total accesses: %d\n", access_count);
        printf("GET hits: %d\n", get_hits);
        printf("GET misses: %d\n", get_misses);
        printf("PUT operations: %d\n", put_count);
        if (access_count > 0) {
            printf("Hit rate: %.2f%%\n", 100.0 * get_hits / access_count);
        }
        printf("\nTimestamps logged to: %s\n", TIMESTAMP_FILE);
    }
    
    // Write total access count to client.log
    FILE *log_file = fopen("client.log", "w");
    if (log_file) {
        fprintf(log_file, "%d\n", access_count);
        fclose(log_file);
        printf("Total access count written to: client.log\n");
    } else {
        fprintf(stderr, "Warning: Failed to write to client.log\n");
    }
    
    // Cleanup
    free(key);
    free(value);
    fclose(timestamp_file);
    memcached_free(memc);
    
    return 0;
}
