#ifndef BUSY_CHECKING_A_KEY_H
#define BUSY_CHECKING_A_KEY_H

#include <stddef.h>

// Monitor a key and return the final check interval in milliseconds
// Returns -1.0 on error
double monitor_key_residence(size_t key_size, size_t value_size, char *host, int port);

#endif // BUSY_CHECKING_A_KEY_H
