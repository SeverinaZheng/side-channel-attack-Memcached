# side-channel-attack-Memcached

## Steps
1. Start the memcached following the instructions here: https://github.com/memcached/memcached. Use telnet to confirm the Memcached is up and running. Use stats to see what's the current status of database, such as number of keys inserted (`stats slab` is another useful command to see the slab class distribution)
2.  `sudo apt install libmemcached-tools` to install memcaslap. Then `memcaslap -s 127.0.0.1:11211 -S 5s` will insert key-value pairs and start benchmarking.
3.  Compile zipfian_value.c by `gcc zipfian_value.c -o zipfian_value -lmemcached`. Then execute `./zipfian_value -n 20000 -k 5000 -v 128` will insert a bunch of key-value pairs. [TODO: it is not a zipfian access pattern now, just an illustration of how to insert specific keys and values].
