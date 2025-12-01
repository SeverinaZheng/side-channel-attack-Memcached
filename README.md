# side-channel-attack-Memcached

## Steps
1. Start the memcached following the instructions here: https://github.com/memcached/memcached. Use telnet to confirm the Memcached is up and running. Use stats to see what's the current status of database, such as number of keys inserted (`stats slab` is another useful command to see the slab class distribution)
2. Start memcached: `./memcached` under the memcached/ directory, and use `./memcached -o slab_automove=0`  to disable slab rebalance.
3. Use `python monitor.py` to show the stats of current runnign memcached instance: status of slab classes, number of objects etc.
4. To warm up the cache, use `memcaslap -s 127.0.0.1:11211 -F ./warm_up.cfg -t 10s`.
5. Lauch the attacks from customized code. Examples can be found in Prime_and_Probe/workflow.txt
