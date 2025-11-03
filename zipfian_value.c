#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <getopt.h>
#include <libmemcached/memcached.h>

int main(int argc, char **argv) {
	const char *host = "127.0.0.1";
	uint16_t port = 11211;
	long ops = 10000;       // total operations
	long keyspace = 1000;   // number of distinct keys
	size_t value_size = 64; // bytes
	int opt;

	while ((opt = getopt(argc, argv, "h:p:n:k:v:")) != -1) {
		switch (opt) {
			case 'h': host = optarg; break;
			case 'p': port = (uint16_t)atoi(optarg); break;
			case 'n': ops = atol(optarg); break;
			case 'k': keyspace = atol(optarg); break;
			case 'v': value_size = (size_t)atoi(optarg); break;
			default:
				fprintf(stderr, "Usage: %s [-h host] [-p port] [-n ops] [-k keyspace] [-v value_size]\n", argv[0]);
				return 1;
		}
	}

	if (keyspace <= 0 || ops <= 0) {
		fprintf(stderr, "keyspace and ops must be > 0\n");
		return 1;
	}

	srand((unsigned)time(NULL));

	// Create memcached client and add server
	memcached_st *memc = memcached_create(NULL);
	if (!memc) {
		fprintf(stderr, "memcached_create failed\n");
		return 1;
	}

	memcached_server_st *servers = NULL;
	servers = memcached_server_list_append(servers, host, port, NULL);
	if (!servers) {
		fprintf(stderr, "memcached_server_list_append failed\n");
		memcached_free(memc);
		return 1;
	}
	if (memcached_server_push(memc, servers) != MEMCACHED_SUCCESS) {
		fprintf(stderr, "memcached_server_push failed\n");
		memcached_server_list_free(servers);
		memcached_free(memc);
		return 1;
	}
	memcached_server_list_free(servers);

	// Pre-allocate value buffer for SETs
	char *value = malloc(value_size + 1);
	if (!value) {
		fprintf(stderr, "malloc failed\n");
		memcached_free(memc);
		return 1;
	}
	for (size_t i = 0; i < value_size; i++) value[i] = 'A' + (i % 26);
	value[value_size] = '\0';

	long sets = 0, gets = 0, hits = 0, misses = 0;

	// Perform ops uniformly: each op choose SET or GET with equal probability,
	// and choose a key uniformly from [0, keyspace-1].
	for (long i = 0; i < ops; i++) {
		long kid = rand() % keyspace;
		char key[256];
		snprintf(key, sizeof(key), "key:%ld", kid);

		if ((rand() & 1) == 0) {
			// SET
			memcached_return_t rc = memcached_set(memc, key, strlen(key),
			                                      value, value_size, (time_t)0, (uint32_t)0);
			if (rc != MEMCACHED_SUCCESS) {
				// optionally print error for debugging, but keep output minimal
				// fprintf(stderr, "set error: %s\n", memcached_strerror(memc, rc));
			}
			sets++;
		} else {
			// GET
			size_t ret_len;
			uint32_t flags;
			char *ret = memcached_get(memc, key, strlen(key), &ret_len, &flags, NULL);
			gets++;
			if (ret) {
				hits++;
				free(ret);
			} else {
				misses++;
			}
		}
	}

	// Summary
	printf("ops=%ld keyspace=%ld value_size=%zu -> sets=%ld gets=%ld hits=%ld misses=%ld\n",
	       ops, keyspace, value_size, sets, gets, hits, misses);

	// Cleanup
	free(value);
	memcached_free(memc);

	return 0;
}