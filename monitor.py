#!/usr/bin/env python3
import sys
import time
import argparse
from pymemcache.client.base import Client

def get_slab_stats(client):
    """Retrieve slab statistics from memcached."""
    stats = client.stats(b'slabs')
    slab_data = {}
    
    for key, value in stats.items():
        key_str = key.decode('utf-8') if isinstance(key, bytes) else key
        value_str = value.decode('utf-8') if isinstance(value, bytes) else value
        
        # Parse slab class stats (format: "slabclass:stat")
        if ':' in key_str:
            parts = key_str.split(':')
            if parts[0].isdigit():
                slab_id = int(parts[0])
                stat_name = parts[1]
                
                if slab_id not in slab_data:
                    slab_data[slab_id] = {}
                
                slab_data[slab_id][stat_name] = value_str
    
    return slab_data

def get_items_stats(client):
    """Retrieve per-slab item statistics including evictions."""
    stats = client.stats(b'items')
    items_data = {}
    
    for key, value in stats.items():
        key_str = key.decode('utf-8') if isinstance(key, bytes) else key
        value_str = value.decode('utf-8') if isinstance(value, bytes) else value
        
        # Parse items stats (format: "items:slabclass:stat")
        if key_str.startswith('items:'):
            parts = key_str.split(':')
            if len(parts) >= 3 and parts[1].isdigit():
                slab_id = int(parts[1])
                stat_name = parts[2]
                
                if slab_id not in items_data:
                    items_data[slab_id] = {}
                
                items_data[slab_id][stat_name] = value_str
    
    return items_data

def display_slab_info(slab_data, items_data, prev_slab_data=None, prev_items_data=None):
    """Display slab information in a formatted table."""
    # Clear screen
    print('\033[2J\033[H', end='')
    
    print("=" * 160)
    print(f"{'Memcached Slab Monitor':^160}")
    print(f"{'Time: ' + time.strftime('%Y-%m-%d %H:%M:%S'):^160}")
    print("=" * 160)
    print(f"{'Slab ID':<8} {'Chunk':<10} {'Pages':<8} {'Used':<10} {'Free':<10} {'Hits':<12} {'Evictions':<12} {'Hits/s':<12} {'Evict/s':<12}")
    print("-" * 160)
    
    total_pages = 0
    total_hits = 0
    total_evictions = 0
    total_hits_delta = 0
    total_evictions_delta = 0
    
    for slab_id in sorted(slab_data.keys()):
        slab = slab_data[slab_id]
        
        chunk_size = slab.get('chunk_size', 'N/A')
        total_pages_slab = slab.get('total_pages', '0')
        used_chunks = slab.get('used_chunks', '0')
        free_chunks = slab.get('free_chunks', '0')
        hits = slab.get('get_hits', '0')
        
        # Get evictions from items stats
        evictions = '0'
        if slab_id in items_data:
            evictions = items_data[slab_id].get('evicted', '0')
        
        # Calculate deltas if we have previous data
        hits_delta = '-'
        evictions_delta = '-'
        if prev_slab_data and slab_id in prev_slab_data and prev_items_data:
            try:
                prev_hits = int(prev_slab_data[slab_id].get('get_hits', '0'))
                curr_hits = int(hits)
                hits_delta = str(curr_hits - prev_hits)
                total_hits_delta += (curr_hits - prev_hits)
            except ValueError:
                hits_delta = '-'
            
            if slab_id in prev_items_data:
                try:
                    prev_evict = int(prev_items_data[slab_id].get('evicted', '0'))
                    curr_evict = int(evictions)
                    evictions_delta = str(curr_evict - prev_evict)
                    total_evictions_delta += (curr_evict - prev_evict)
                except ValueError:
                    evictions_delta = '-'
        
        print(f"{slab_id:<8} {chunk_size:<10} {total_pages_slab:<8} {used_chunks:<10} {free_chunks:<10} {hits:<12} {evictions:<12} {hits_delta:<12} {evictions_delta:<12}")
        
        try:
            total_pages += int(total_pages_slab)
            total_hits += int(hits)
            total_evictions += int(evictions)
        except ValueError:
            pass
    
    print("-" * 160)
    delta_hits_str = str(total_hits_delta) if prev_slab_data else '-'
    delta_evict_str = str(total_evictions_delta) if prev_items_data else '-'
    print(f"{'Total:':<8} {'':<10} {total_pages:<8} {'':<10} {'':<10} {total_hits:<12} {total_evictions:<12} {delta_hits_str:<12} {delta_evict_str:<12}")
    print("=" * 160)

def main():
    parser = argparse.ArgumentParser(description='Monitor memcached slab pages')
    parser.add_argument('--host', default='127.0.0.1', help='Memcached host (default: 127.0.0.1)')
    parser.add_argument('--port', type=int, default=11211, help='Memcached port (default: 11211)')
    parser.add_argument('--interval', type=float, default=1.0, help='Refresh interval in seconds (default: 1.0)')
    
    args = parser.parse_args()
    
    try:
        client = Client((args.host, args.port))
        
        print(f"Connecting to memcached at {args.host}:{args.port}...")
        # Test connection
        client.stats()
        
        prev_slab_data = None
        prev_items_data = None
        
        while True:
            try:
                slab_data = get_slab_stats(client)
                items_data = get_items_stats(client)
                display_slab_info(slab_data, items_data, prev_slab_data, prev_items_data)
                
                # Store current data for next iteration
                prev_slab_data = slab_data
                prev_items_data = items_data
                
                time.sleep(args.interval)
            except KeyboardInterrupt:
                print("\n\nMonitoring stopped by user.")
                break
            except Exception as e:
                print(f"\nError retrieving stats: {e}")
                time.sleep(args.interval)
        
        client.close()
        
    except Exception as e:
        print(f"Failed to connect to memcached: {e}", file=sys.stderr)
        sys.exit(1)

if __name__ == '__main__':
    main()
