/*
 * analyze_value_sizes.c
 * 
 * Analyzes the average final check interval for different value sizes.
 * 
 * USAGE:
 *   ./analyze_value_sizes <key_size> <num_iterations> <value_size1> [value_size2] ...
 * 
 * PARAMETERS:
 *   key_size         - Size of the key in bytes
 *   num_iterations   - Number of iterations to average per value size
 *   value_sizeN      - Value sizes to test (at least one required)
 * 
 * EXAMPLES:
 *   # Test key_size=20 with value sizes 100, 200, 500 (5 iterations each)
 *   ./analyze_value_sizes 20 5 100 200 500
 * 
 *   # Test multiple value sizes
 *   ./analyze_value_sizes 30 10 128 256 512 1024 2048
 * 
 * COMPILATION:
 *   gcc -Wall -o analyze_value_sizes analyze_value_sizes.c busy_checking_a_key.c -lmemcached -lrt -lm
 */

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <math.h>
#include "busy_checking_a_key.h"

int main(int argc, char *argv[]) {
    if (argc < 4) {
        fprintf(stderr, "Usage: %s <key_size> <num_iterations> <value_size1> [value_size2] ...\n", argv[0]);
        fprintf(stderr, "\nExample:\n");
        fprintf(stderr, "  %s 20 5 100 200 500\n", argv[0]);
        return 1;
    }
    
    size_t key_size = atoi(argv[1]);
    int num_iterations = atoi(argv[2]);
    int num_value_sizes = argc - 3;
    
    if (key_size == 0 || key_size > 250) {
        fprintf(stderr, "Invalid key size. Must be between 1 and 250\n");
        return 1;
    }
    
    if (num_iterations <= 0) {
        fprintf(stderr, "Invalid number of iterations. Must be positive\n");
        return 1;
    }
    
    char *host = "localhost";
    int port = 11211;
    
    printf("=== Memcached Value Size Analysis ===\n");
    printf("Server: %s:%d\n", host, port);
    printf("Key size: %zu bytes\n", key_size);
    printf("Iterations per value size: %d\n", num_iterations);
    printf("Number of value sizes to test: %d\n\n", num_value_sizes);
    
    // Parse value sizes
    size_t *value_sizes = malloc(num_value_sizes * sizeof(size_t));
    if (!value_sizes) {
        fprintf(stderr, "Failed to allocate memory for value sizes\n");
        return 1;
    }
    
    for (int i = 0; i < num_value_sizes; i++) {
        value_sizes[i] = atoi(argv[i + 3]);
        if (value_sizes[i] == 0) {
            fprintf(stderr, "Invalid value size: %s\n", argv[i + 3]);
            free(value_sizes);
            return 1;
        }
    }
    
    // Test each value size
    printf("%-15s %-20s %-20s %-20s %-20s\n", 
           "Value Size", "Avg Final Interval", "Min Interval", "Max Interval", "Std Dev");
    printf("---------------------------------------------------------------------------------------------\n");
    
    for (int v = 0; v < num_value_sizes; v++) {
        size_t value_size = value_sizes[v];
        double *intervals = malloc(num_iterations * sizeof(double));
        if (!intervals) {
            fprintf(stderr, "Failed to allocate memory for intervals\n");
            free(value_sizes);
            return 1;
        }
        
        int success_count = 0;
        double sum = 0.0;
        double min_interval = 1e9;
        double max_interval = 0.0;
        
        printf("Testing value_size=%zu bytes: ", value_size);
        fflush(stdout);
        
        for (int iter = 0; iter < num_iterations; iter++) {
            printf(".");
            fflush(stdout);
            
            double interval = monitor_key_residence(key_size, value_size, host, port);
            
            if (interval > 0) {
                intervals[success_count] = interval;
                sum += interval;
                if (interval < min_interval) min_interval = interval;
                if (interval > max_interval) max_interval = interval;
                success_count++;
            }
            
            // Small delay between iterations
            usleep(100000);  // 100ms
        }
        
        printf(" Done!\n");
        
        if (success_count > 0) {
            double avg = sum / success_count;
            
            // Calculate standard deviation
            double variance = 0.0;
            for (int i = 0; i < success_count; i++) {
                double diff = intervals[i] - avg;
                variance += diff * diff;
            }
            double std_dev = (success_count > 1) ? sqrt(variance / (success_count - 1)) : 0.0;
            
            printf("%-15zu %-20.2f %-20.2f %-20.2f %-20.2f\n",
                   value_size, avg, min_interval, max_interval, std_dev);
        } else {
            printf("%-15zu %-20s %-20s %-20s %-20s\n",
                   value_size, "FAILED", "N/A", "N/A", "N/A");
        }
        
        free(intervals);
    }
    
    printf("\n");
    free(value_sizes);
    
    return 0;
}
