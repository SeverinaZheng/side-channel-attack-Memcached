/*
 * insert_at_rate.c
 * 
 * Inserts randomized key-value pairs into memcached at a specified rate.
 * 
 * USAGE:
 *   ./insert_at_rate <key_size> <value_size> <insertions_per_sec> [duration_sec] [host] [port]
 * 
 * PARAMETERS:
 *   key_size            - Size of the key in bytes (1-250)
 *   value_size          - Size of the value in bytes (1-1048576)
 *   insertions_per_sec  - Target insertion rate (operations per second)
 *   duration_sec        - Duration to run in seconds (default: 60, use 0 for infinite)
 *   host                - Memcached server hostname (default: localhost)
 *   port                - Memcached server port (default: 11211)
 * 
 * EXAMPLES:
 *   # Insert 1000 ops/sec for 60 seconds with key_size=20, value_size=100
 *   ./insert_at_rate 20 100 1000
 * 
 *   # Insert 5000 ops/sec for 120 seconds
 *   ./insert_at_rate 30 256 5000 120
 * 
 *   # Run indefinitely at 10000 ops/sec
 *   ./insert_at_rate 20 512 10000 0
 * 
 *   # Specify custom server
 *   ./insert_at_rate 20 100 1000 60 192.168.1.100 11211
 * 
 * COMPILATION:
 *   gcc -Wall -o insert_at_rate insert_at_rate.c -lmemcached -lrt
 * 
 * WARNING: The real insertion rate is recorded in RATE column, and will likely be lower than the target rate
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

volatile sig_atomic_t keep_running = 1;

void signal_handler(int signum) {
    keep_running = 0;
}

// Calculate time difference in microseconds
long long time_diff_us(struct timespec *start, struct timespec *end) {
    long long diff = (end->tv_sec - start->tv_sec) * 1000000LL;
    diff += (end->tv_nsec - start->tv_nsec) / 1000;
    return diff;
}

// Generate random alphanumeric string
void generate_random_string(char *str, size_t length) {
    static const char charset[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    for (size_t i = 0; i < length - 1; i++) {
        str[i] = charset[rand() % (sizeof(charset) - 1)];
    }
    str[length - 1] = '\0';
}

int main(int argc, char *argv[]) {
    if (argc < 4) {
        fprintf(stderr, "Usage: %s <key_size> <value_size> <insertions_per_sec> [duration_sec] [host] [port]\n", argv[0]);
        fprintf(stderr, "\nExample:\n");
        fprintf(stderr, "  %s 20 100 1000 60\n", argv[0]);
        return 1;
    }
    
    size_t key_size = atoi(argv[1]);
    size_t value_size = atoi(argv[2]);
    int insertions_per_sec = atoi(argv[3]);
    int duration_sec = (argc >= 5) ? atoi(argv[4]) : 60;
    char *host = (argc >= 6) ? argv[5] : "localhost";
    int port = (argc >= 7) ? atoi(argv[6]) : 11211;
    
    if (key_size == 0 || key_size > MAX_KEY_SIZE) {
        fprintf(stderr, "Invalid key size. Must be between 1 and %d\n", MAX_KEY_SIZE);
        return 1;
    }
    
    if (value_size == 0 || value_size > MAX_VALUE_SIZE) {
        fprintf(stderr, "Invalid value size. Must be between 1 and %d\n", MAX_VALUE_SIZE);
        return 1;
    }
    
    if (insertions_per_sec <= 0) {
        fprintf(stderr, "Invalid insertion rate. Must be positive\n");
        return 1;
    }
    
    // Setup signal handler for graceful shutdown
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    printf("=== Memcached Insertion Rate Controller ===\n");
    printf("Server: %s:%d\n", host, port);
    printf("Key size: %zu bytes\n", key_size);
    printf("Value size: %zu bytes\n", value_size);
    printf("Target rate: %d insertions/sec\n", insertions_per_sec);
    printf("Duration: %s\n", duration_sec == 0 ? "infinite" : 
           (char[32]){0} + sprintf((char[32]){0}, "%d seconds", duration_sec));
    printf("\n");
    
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
    
    printf("Connected successfully!\n\n");
    
    // Allocate buffers
    char *key = malloc(key_size + 1);
    char *value = malloc(value_size);
    
    if (!key || !value) {
        fprintf(stderr, "Failed to allocate memory\n");
        free(key);
        free(value);
        memcached_free(memc);
        return 1;
    }
    
    // Calculate sleep time between insertions (in microseconds)
    long long target_interval_us = 1000000LL / insertions_per_sec;
    
    struct timespec start_time, current_time, last_insert_time;
    clock_gettime(CLOCK_REALTIME, &start_time);
    last_insert_time = start_time;
    
    int total_insertions = 0;
    int successful_insertions = 0;
    int failed_insertions = 0;
    
    printf("Starting insertions... (Press Ctrl+C to stop)\n\n");
    
    while (keep_running) {
        // Check if duration exceeded
        clock_gettime(CLOCK_REALTIME, &current_time);
        double elapsed_sec = (current_time.tv_sec - start_time.tv_sec) + 
                            (current_time.tv_nsec - start_time.tv_nsec) / 1e9;
        
        if (duration_sec > 0 && elapsed_sec >= duration_sec) {
            break;
        }
        
        // Generate random key and value
        generate_random_string(key, key_size + 1);
        generate_random_string(value, value_size);
        
        // Insert into memcached
        rc = memcached_set(memc, key, key_size, value, value_size, (time_t)0, (uint32_t)0);
        
        if (rc == MEMCACHED_SUCCESS) {
            successful_insertions++;
        } else {
            failed_insertions++;
        }
        total_insertions++;
        
        // Print statistics every second
        if (total_insertions % insertions_per_sec == 0) {
            double actual_rate = total_insertions / elapsed_sec;
            printf("Elapsed: %.1fs | Total: %d | Success: %d | Failed: %d | Rate: %.1f ops/sec\n",
                   elapsed_sec, total_insertions, successful_insertions, failed_insertions, actual_rate);
        }
        
        // Calculate sleep time to maintain target rate
        clock_gettime(CLOCK_REALTIME, &current_time);
        long long time_since_last = time_diff_us(&last_insert_time, &current_time);
        long long sleep_time = target_interval_us - time_since_last;
        
        if (sleep_time > 0) {
            usleep(sleep_time);
        }
        
        clock_gettime(CLOCK_REALTIME, &last_insert_time);
    }
    
    // Final statistics
    clock_gettime(CLOCK_REALTIME, &current_time);
    double total_elapsed = (current_time.tv_sec - start_time.tv_sec) + 
                          (current_time.tv_nsec - start_time.tv_nsec) / 1e9;
    
    printf("\n=== Final Statistics ===\n");
    printf("Total time: %.2f seconds\n", total_elapsed);
    printf("Total insertions: %d\n", total_insertions);
    printf("Successful: %d\n", successful_insertions);
    printf("Failed: %d\n", failed_insertions);
    printf("Average rate: %.2f ops/sec\n", total_insertions / total_elapsed);
    printf("Success rate: %.2f%%\n", 100.0 * successful_insertions / total_insertions);
    
    // Cleanup
    free(key);
    free(value);
    memcached_free(memc);
    
    return 0;
}
