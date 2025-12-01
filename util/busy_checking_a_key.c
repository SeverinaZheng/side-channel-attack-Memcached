/*
 * busy_checking_a_key.c
 * 
 * Library for monitoring the residence time of a key in memcached.
 * 
 * COMPILATION:
 *   gcc -Wall -c busy_checking_a_key.c -o busy_checking_a_key.o
 */

#define _POSIX_C_SOURCE 199309L
#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <libmemcached/memcached.h>

#define MAX_KEY_SIZE 250
#define MAX_VALUE_SIZE 1024 * 1024  // 1MB
#define INITIAL_CHECK_INTERVAL_US 800  // Initial check interval: 5 microseconds

// Calculate time difference in milliseconds
double time_diff_ms(struct timespec *start, struct timespec *end) {
    double diff = (end->tv_sec - start->tv_sec) * 1000.0;
    diff += (end->tv_nsec - start->tv_nsec) / 1000000.0;
    return diff;
}

// Monitor a key and return the final check interval in milliseconds
// Returns -1.0 on error
double monitor_key_residence(size_t key_size, size_t value_size, char *host, int port) {
    if (key_size == 0 || key_size > MAX_KEY_SIZE) {
        fprintf(stderr, "Invalid key size. Must be between 1 and %d\n", MAX_KEY_SIZE);
        return -1.0;
    }
    
    if (value_size == 0 || value_size > MAX_VALUE_SIZE) {
        fprintf(stderr, "Invalid value size. Must be between 1 and %d\n", MAX_VALUE_SIZE);
        return -1.0;
    }
    
    // Initialize memcached connection
    memcached_st *memc = memcached_create(NULL);
    if (!memc) {
        fprintf(stderr, "Failed to create memcached object\n");
        return -1.0;
    }
    
    memcached_return_t rc;
    memcached_server_st *servers = memcached_server_list_append(NULL, host, port, &rc);
    rc = memcached_server_push(memc, servers);
    memcached_server_list_free(servers);
    
    if (rc != MEMCACHED_SUCCESS) {
        fprintf(stderr, "Failed to connect: %s\n", memcached_strerror(memc, rc));
        memcached_free(memc);
        return -1.0;
    }
    
    // Generate key
    char *key = malloc(key_size + 1);
    if (!key) {
        fprintf(stderr, "Failed to allocate key\n");
        memcached_free(memc);
        return -1.0;
    }
    snprintf(key, key_size + 1, "test_key_%ld", (long)time(NULL));
    size_t actual_key_len = strlen(key);
    if (actual_key_len < key_size) {
        memset(key + actual_key_len, 'X', key_size - actual_key_len);
        key[key_size] = '\0';
    }
    
    // Generate value
    char *value = malloc(value_size);
    if (!value) {
        fprintf(stderr, "Failed to allocate value\n");
        free(key);
        memcached_free(memc);
        return -1.0;
    }
    memset(value, 'A', value_size);
    value[value_size - 1] = '\0';
    
    // Insert key-value pair
    struct timespec insert_time, now;
    rc = memcached_set(memc, key, strlen(key), value, value_size, (time_t)0, (uint32_t)0);
    
    if (rc != MEMCACHED_SUCCESS) {
        fprintf(stderr, "Failed to insert key: %s\n", memcached_strerror(memc, rc));
        free(key);
        free(value);
        memcached_free(memc);
        return -1.0;
    }
    
    clock_gettime(CLOCK_REALTIME, &insert_time);
    
    // Busy check loop
    int check_count = 0;
    double current_interval_us = INITIAL_CHECK_INTERVAL_US;
    double final_interval_ms = -1.0;
    size_t value_length;
    uint32_t flags;
    char *retrieved_value;
    
    while (1) {
        usleep((useconds_t)current_interval_us);
        
        retrieved_value = memcached_get(memc, key, strlen(key),
                                       &value_length, &flags, &rc);
        check_count++;
        
        clock_gettime(CLOCK_REALTIME, &now);
        //double elapsed = time_diff_ms(&insert_time, &now);
        
        if (rc == MEMCACHED_SUCCESS) {
            free(retrieved_value);
            current_interval_us *= 1.1;
        } else if (rc == MEMCACHED_NOTFOUND) {
            // Key was evicted - return final interval in milliseconds
            final_interval_ms = current_interval_us / 1000.0;
            break;
        } else {
            fprintf(stderr, "Error checking key: %s\n", memcached_strerror(memc, rc));
            break;
        }
    }
    
    // Cleanup
    free(key);
    free(value);
    memcached_free(memc);
    
    return final_interval_ms;
}
