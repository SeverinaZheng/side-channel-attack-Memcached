#!/usr/bin/env python3
"""
Plot slab class page counts over time from monitoring data.
Each slab class is plotted as a separate line.

Input format: timestamp, class1:count1, class2:count2, ...
"""
import matplotlib.pyplot as plt
import argparse
from collections import defaultdict

def read_data(filename):
    """Read time and pages data for all slab classes from the file.
    
    Returns:
        times: List of timestamps
        slab_data: Dict of {slab_id: [counts over time]}
        chunk_sizes: Dict of {slab_id: chunk_size} (if available in header)
    """
    times = []
    slab_data = defaultdict(list)
    chunk_sizes = {}
    
    with open(filename, 'r') as f:
        for line in f:
            line = line.strip()
            
            # Parse chunk size info from header
            if line.startswith('# Slab classes:'):
                # Format: # Slab classes: class1=96B, class2=120B, ...
                parts = line.split(':', 1)[1].strip().split(',')
                for part in parts:
                    part = part.strip()
                    if '=' in part:
                        class_part, size_part = part.split('=')
                        slab_id = int(class_part.replace('class', ''))
                        chunk_size = int(size_part.replace('B', ''))
                        chunk_sizes[slab_id] = chunk_size
                continue
            
            # Skip other comment lines
            if line.startswith('#'):
                continue
            
            # Parse data line: timestamp, class1:count1, class2:count2, ...
            if line:
                parts = line.split(',')
                if len(parts) >= 2:
                    time_val = float(parts[0].strip())
                    times.append(time_val)
                    
                    # Track which slab classes have data in this line
                    current_line_slabs = {}
                    
                    # Parse each slab class count
                    for i in range(1, len(parts)):
                        class_count = parts[i].strip()
                        if ':' in class_count:
                            slab_id_str, count_str = class_count.split(':')
                            slab_id = int(slab_id_str)
                            count = int(count_str)
                            current_line_slabs[slab_id] = count
                    
                    # Add data to slab_data, padding with 0 if slab class appeared later
                    for slab_id in current_line_slabs:
                        # Pad with zeros if this slab class is shorter than others
                        while len(slab_data[slab_id]) < len(times) - 1:
                            slab_data[slab_id].append(0)
                        slab_data[slab_id].append(current_line_slabs[slab_id])
    
    # Ensure all slab classes have the same length by padding with zeros
    max_length = len(times)
    for slab_id in slab_data:
        while len(slab_data[slab_id]) < max_length:
            slab_data[slab_id].append(0)
    
    return times, dict(slab_data), chunk_sizes

def plot_slab_pages(times, slab_data, chunk_sizes, output_file, show_legend=True, max_time=None):
    """Plot the slab class pages over time, each class as a separate line."""
    plt.figure(figsize=(14, 8))
    
    # Sort slab classes by ID for consistent ordering
    sorted_slab_ids = sorted(slab_data.keys())
    
    # Plot each slab class
    for slab_id in sorted_slab_ids:
        counts = slab_data[slab_id]
        
        # Only plot if there's at least one non-zero value
        if max(counts) > 0:
            # Create label with chunk size if available
            if slab_id in chunk_sizes:
                label = f"Class {slab_id} ({chunk_sizes[slab_id]}B)"
            else:
                label = f"Class {slab_id}"
            
            plt.plot(times, counts, linewidth=2, marker='o', markersize=3, label=label)
    
    plt.xlabel('Time (seconds)', fontsize=20)
    plt.ylabel('Number of Pages', fontsize=20)
    plt.title('Slab Class Page Counts Over Time', fontsize=22, fontweight='bold')
    plt.grid(True, alpha=0.3)
    plt.tick_params(axis='both', which='major', labelsize=18)
    
    # Set x-axis limits if max_time is specified
    if max_time is not None:
        plt.xlim(0, max_time)
    
    if show_legend:
        plt.legend(bbox_to_anchor=(1.05, 1), loc='upper left', fontsize=14)
    
    plt.tight_layout()
    
    plt.savefig(output_file, format='pdf', bbox_inches='tight')
    print(f"Plot saved to {output_file}")

def main():
    parser = argparse.ArgumentParser(description='Plot slab class pages from monitoring data')
    parser.add_argument('--input', default='slab_class_count.txt', help='Input data file (default: slab_class_count.txt)')
    parser.add_argument('--output', default='slab_class_count.pdf', help='Output file (default: slab_class_count.pdf)')
    parser.add_argument('--no-legend', action='store_true', help='Hide legend')
    parser.add_argument('--max-time', type=float, default=None,
                       help='Only plot first X seconds on x-axis (limits display range)')
    
    args = parser.parse_args()
    
    try:
        print(f"Reading data from {args.input}...")
        times, slab_data, chunk_sizes = read_data(args.input)
        
        if not times:
            print(f"Error: No data found in {args.input}")
            return
        
        print(f"Found {len(times)} data points")
        print(f"Time range: {times[0]:.1f}s to {times[-1]:.1f}s")
        print(f"Number of slab classes: {len(slab_data)}")
        
        # Filter data if max_time is specified
        if args.max_time is not None:
            print(f"\nLimiting display to first {args.max_time} seconds")
        
        # Show statistics for each slab class
        print("\nSlab class statistics:")
        for slab_id in sorted(slab_data.keys()):
            counts = slab_data[slab_id]
            max_pages = max(counts)
            if max_pages > 0:
                chunk_size = chunk_sizes.get(slab_id, '?')
                print(f"  Class {slab_id} ({chunk_size}B): max={max_pages} pages")
        
        plot_slab_pages(times, slab_data, chunk_sizes, args.output, 
                       show_legend=not args.no_legend, max_time=args.max_time)
        
    except FileNotFoundError:
        print(f"Error: File '{args.input}' not found")
    except Exception as e:
        print(f"Error: {e}")
        import traceback
        traceback.print_exc()

if __name__ == '__main__':
    main()
