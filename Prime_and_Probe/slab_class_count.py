#!/usr/bin/env python3
"""
Monitor all memcached slab classes and collect page counts over time.

Output format: timestamp, class1:count1, class2:count2, ...
Example: 0.0, 1:0, 2:5, 3:10, 4:0, ...

Usage:
    python slab_class_count.py <duration_seconds> [--output FILE]
"""
import sys
import time
import argparse
from pymemcache.client.base import Client

def get_all_slab_class_pages(client):
    """Retrieve the number of pages (total_pages) for all slab classes."""
    stats = client.stats(b'slabs')
    
    # Dictionary to store slab_id -> {chunk_size, total_pages}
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
                
                if stat_name == 'chunk_size':
                    slab_data[slab_id]['chunk_size'] = int(value_str)
                elif stat_name == 'total_pages':
                    slab_data[slab_id]['total_pages'] = int(value_str)
    
    return slab_data

def main():
    parser = argparse.ArgumentParser(description='Monitor all slab classes and write counts to file')
    parser.add_argument('duration', type=int, help='Duration to monitor in seconds')
    parser.add_argument('--host', default='127.0.0.1', help='Memcached host (default: 127.0.0.1)')
    parser.add_argument('--port', type=int, default=11211, help='Memcached port (default: 11211)')
    parser.add_argument('--output', default='slab_class_count.txt', help='Output file (default: slab_class_count.txt)')
    
    args = parser.parse_args()
    
    try:
        client = Client((args.host, args.port))
        
        print(f"Connecting to memcached at {args.host}:{args.port}...")
        print(f"Monitoring all slab classes for {args.duration} seconds...")
        print(f"Writing output to {args.output}")
        
        # Test connection and get initial slab data to determine format
        initial_slab_data = get_all_slab_class_pages(client)
        
        # Track all slab classes seen so far (will be updated dynamically)
        all_slab_ids = set(initial_slab_data.keys())
        all_chunk_sizes = {}
        
        for slab_id, data in initial_slab_data.items():
            if 'chunk_size' in data:
                all_chunk_sizes[slab_id] = data['chunk_size']
        
        print(f"Initially found {len(all_slab_ids)} slab classes: {sorted(all_slab_ids)}")
        
        # Open output file
        with open(args.output, 'w') as f:
            # Write initial header
            f.write("# All slab classes total_pages count\n")
            f.write("# Format: timestamp, class1:count1, class2:count2, ...\n")
            f.write("# Note: New slab classes may appear over time as memcached allocates them\n")
            
            start_time = time.time()
            elapsed = 0
            
            while elapsed < args.duration:
                try:
                    # Get all slab class pages
                    slab_data = get_all_slab_class_pages(client)
                    
                    # Update our tracking of all slab classes seen
                    new_slab_ids = set(slab_data.keys()) - all_slab_ids
                    if new_slab_ids:
                        print(f"\n[{elapsed:6.1f}s] New slab class(es) detected: {sorted(new_slab_ids)}")
                        all_slab_ids.update(new_slab_ids)
                        # Update chunk sizes for new slab classes
                        for slab_id in new_slab_ids:
                            if 'chunk_size' in slab_data[slab_id]:
                                all_chunk_sizes[slab_id] = slab_data[slab_id]['chunk_size']
                    
                    # Always use the full sorted list of all slab classes seen so far
                    sorted_slab_ids = sorted(all_slab_ids)
                    
                    # Build output line: timestamp, class1:count1, class2:count2, ...
                    output_parts = [f"{elapsed:.1f}"]
                    for slab_id in sorted_slab_ids:
                        pages = slab_data.get(slab_id, {}).get('total_pages', 0)
                        output_parts.append(f"{slab_id}:{pages}")
                    
                    # Write to file
                    f.write(", ".join(output_parts) + "\n")
                    f.flush()  # Ensure data is written immediately
                    
                    # Print to console for monitoring (show only non-zero counts)
                    non_zero_slabs = []
                    for slab_id in sorted_slab_ids:
                        pages = slab_data.get(slab_id, {}).get('total_pages', 0)
                        if pages > 0:
                            chunk_size = slab_data[slab_id].get('chunk_size', 0)
                            non_zero_slabs.append(f"class{slab_id}({chunk_size}B):{pages}")
                    
                    # if non_zero_slabs:
                    #     print(f"[{elapsed:6.1f}s] {', '.join(non_zero_slabs)}")
                    # else:
                    #     print(f"[{elapsed:6.1f}s] All slab classes empty")
                    
                    # Wait 1 second
                    time.sleep(1.0)
                    elapsed = time.time() - start_time
                    
                except KeyboardInterrupt:
                    print("\n\nMonitoring stopped by user.")
                    break
                except Exception as e:
                    print(f"\nError retrieving stats: {e}")
                    time.sleep(1.0)
                    elapsed = time.time() - start_time
        
        # Write summary comment at the end with all slab classes seen
        with open(args.output, 'a') as f:
            f.write(f"\n# Summary: Total {len(all_slab_ids)} slab classes observed\n")
            chunk_size_list = []
            for slab_id in sorted(all_slab_ids):
                chunk_size = all_chunk_sizes.get(slab_id, '?')
                chunk_size_list.append(f"class{slab_id}={chunk_size}B")
            f.write(f"# Slab classes: {', '.join(chunk_size_list)}\n")
        
        client.close()
        print(f"\nMonitoring complete. Data written to {args.output}")
        print(f"Total slab classes observed: {len(all_slab_ids)}")
        
    except Exception as e:
        print(f"Failed to connect to memcached: {e}", file=sys.stderr)
        sys.exit(1)

if __name__ == '__main__':
    main()
