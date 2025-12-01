"""
Plot comparison of client access patterns and attacker detections.

Usage:
    python plot_attacker_client_compare.py <client_file> <attacker_file> [output_file] [--start-time SECONDS] [--max-time SECONDS]

Arguments:
    client_file   - Path to client_access.timestamp file
    attacker_file - Path to attacker_guess.timestamp file
    output_file   - Optional: save plot to file (default: client_attacker_comparison.pdf)
    --start-time  - Optional: only plot events after X seconds (default: 0)
    --max-time    - Optional: only plot first X seconds on x-axis (default: all data)

Example:
    python plot_attacker_client_compare.py client_access.timestamp attacker_guess.timestamp
    python plot_attacker_client_compare.py client_access.timestamp attacker_guess.timestamp comparison.pdf
    python plot_attacker_client_compare.py client_access.timestamp attacker_guess.timestamp --start-time 10
    python plot_attacker_client_compare.py client_access.timestamp attacker_guess.timestamp --max-time 30
    python plot_attacker_client_compare.py client_access.timestamp attacker_guess.timestamp out.pdf --start-time 5 --max-time 20
"""

import sys
import pandas as pd
import matplotlib.pyplot as plt
import numpy as np
import argparse

def parse_client_file(filename):
    """Parse client access timestamp file."""
    data = {
        'timestamp': [],
        'access_num': [],
        'operation': [],
        'result': []
    }
    
    with open(filename, 'r') as f:
        for line in f:
            # Skip comments
            if line.startswith('#') or line.strip() == '':
                continue
            
            parts = [p.strip() for p in line.split(',')]
            if len(parts) >= 4:
                data['timestamp'].append(int(parts[0]))
                data['access_num'].append(int(parts[1]))
                data['operation'].append(parts[2])
                data['result'].append(parts[3])
    
    return pd.DataFrame(data)

def parse_attacker_file(filename):
    """Parse attacker detection timestamp file."""
    data = {
        'timestamp': [],
        'detection_num': [],
        'event': []
    }
    
    with open(filename, 'r') as f:
        for line in f:
            # Skip comments
            if line.startswith('#') or line.strip() == '':
                continue
            
            parts = [p.strip() for p in line.split(',')]
            if len(parts) >= 3:
                data['timestamp'].append(int(parts[0]))
                data['detection_num'].append(int(parts[1]))
                data['event'].append(parts[2])
    
    return pd.DataFrame(data)

def plot_comparison(client_df, attacker_df, output_file=None, start_time=0, max_time=None):
    """Create comparison plot with 4 rows."""
    
    # Convert timestamps to relative time in seconds
    if len(client_df) > 0:
        min_timestamp = client_df['timestamp'].min()
        if len(attacker_df) > 0:
            min_timestamp = min(min_timestamp, attacker_df['timestamp'].min())
    elif len(attacker_df) > 0:
        min_timestamp = attacker_df['timestamp'].min()
    else:
        print("Error: No data to plot")
        return
    
    client_df['time_sec'] = (client_df['timestamp'] - min_timestamp) / 1e9
    if len(attacker_df) > 0:
        attacker_df['time_sec'] = (attacker_df['timestamp'] - min_timestamp) / 1e9
    
    # Filter data based on start_time
    if start_time > 0:
        client_df = client_df[client_df['time_sec'] >= start_time].copy()
        if len(attacker_df) > 0:
            attacker_df = attacker_df[attacker_df['time_sec'] >= start_time].copy()
        print(f"Filtering data: only showing events after {start_time} seconds")
        print(f"  Client events after filtering: {len(client_df)}")
        print(f"  Attacker events after filtering: {len(attacker_df)}")
    
    # Filter data based on max_time
    if max_time is not None:
        client_df = client_df[client_df['time_sec'] <= max_time].copy()
        if len(attacker_df) > 0:
            attacker_df = attacker_df[attacker_df['time_sec'] <= max_time].copy()
        print(f"Limiting x-axis: only showing first {max_time} seconds")
        print(f"  Client events in range: {len(client_df)}")
        print(f"  Attacker events in range: {len(attacker_df)}")
    
    # Separate client operations
    get_hits = client_df[(client_df['operation'] == 'GET') & (client_df['result'] == 'HIT')]
    get_misses = client_df[(client_df['operation'] == 'GET') & (client_df['result'] == 'MISS')]
    puts = client_df[(client_df['operation'] == 'PUT') & (client_df['result'] == 'SUCCESS')]
    
    # Create figure with 4 subplots (rows)
    fig, axes = plt.subplots(4, 1, figsize=(14, 10), sharex=True)
    fig.suptitle('Client Access vs Attacker Detection Timeline', fontsize=24, fontweight='bold')
    
    # Row 1: Client GET HITs
    axes[0].scatter(get_hits['time_sec'], np.ones(len(get_hits)), 
                   color='green', marker='o', s=50, alpha=0.6, label='GET HIT')
    axes[0].set_ylabel('Client\nGET HIT', fontsize=20, fontweight='bold')
    axes[0].set_ylim(0.5, 1.5)
    axes[0].set_yticks([])
    axes[0].grid(True, alpha=0.3)
    axes[0].legend(loc='upper right', fontsize=20)
    axes[0].tick_params(axis='x', labelsize=20)
    
    # Row 2: Client GET MISSes
    axes[1].scatter(get_misses['time_sec'], np.ones(len(get_misses)), 
                   color='red', marker='x', s=50, alpha=0.6, label='GET MISS')
    axes[1].set_ylabel('Client\nGET MISS', fontsize=20, fontweight='bold')
    axes[1].set_ylim(0.5, 1.5)
    axes[1].set_yticks([])
    axes[1].grid(True, alpha=0.3)
    axes[1].legend(loc='upper right', fontsize=20)
    axes[1].tick_params(axis='x', labelsize=20)
    
    # Row 3: Client PUTs
    axes[2].scatter(puts['time_sec'], np.ones(len(puts)), 
                   color='blue', marker='s', s=50, alpha=0.6, label='PUT')
    axes[2].set_ylabel('Client\nPUT', fontsize=20, fontweight='bold')
    axes[2].set_ylim(0.5, 1.5)
    axes[2].set_yticks([])
    axes[2].grid(True, alpha=0.3)
    axes[2].legend(loc='upper right', fontsize=20)
    axes[2].tick_params(axis='x', labelsize=20)
    
    # Row 4: Attacker detections
    if len(attacker_df) > 0:
        axes[3].scatter(attacker_df['time_sec'], np.ones(len(attacker_df)), 
                       color='purple', marker='D', s=80, alpha=0.8, label='Attacker Detection')
    
    axes[3].set_ylabel('Attacker\nDetection', fontsize=20, fontweight='bold')
    axes[3].set_ylim(0.5, 1.5)
    axes[3].set_yticks([])
    axes[3].set_xlabel('Time (seconds)', fontsize=22, fontweight='bold')
    axes[3].grid(True, alpha=0.3)
    axes[3].legend(loc='upper right', fontsize=20)
    axes[3].tick_params(axis='x', labelsize=20)
    
    # Set x-axis limits if max_time is specified
    if max_time is not None:
        for ax in axes:
            ax.set_xlim(start_time, max_time)
    
    plt.tight_layout(rect=[0, 0, 1, 0.96])
    
    if output_file is None:
        output_file = 'client_attacker_comparison.pdf'
    
    plt.savefig(output_file, format='pdf', bbox_inches='tight')
    print(f"Plot saved to: {output_file}")

def main():
    parser = argparse.ArgumentParser(
        description='Plot comparison of client access patterns and attacker detections.',
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""
Examples:
  python plot_attacker_client_compare.py client_access.timestamp attacker_guess.timestamp
  python plot_attacker_client_compare.py client_access.timestamp attacker_guess.timestamp comparison.pdf
  python plot_attacker_client_compare.py client_access.timestamp attacker_guess.timestamp --start-time 10
  python plot_attacker_client_compare.py client_access.timestamp attacker_guess.timestamp --max-time 30
  python plot_attacker_client_compare.py client_access.timestamp attacker_guess.timestamp out.pdf --start-time 5 --max-time 20
        """
    )
    
    parser.add_argument('client_file', help='Path to client_access.timestamp file')
    parser.add_argument('attacker_file', help='Path to attacker_guess.timestamp file')
    parser.add_argument('output_file', nargs='?', default=None, 
                       help='Output PDF file (default: client_attacker_comparison.pdf)')
    parser.add_argument('--start-time', type=float, default=0,
                       help='Only plot events after X seconds (default: 0)')
    parser.add_argument('--max-time', type=float, default=None,
                       help='Only plot first X seconds on x-axis (limits display range)')
    
    args = parser.parse_args()
    
    print(f"Reading client file: {args.client_file}")
    try:
        client_df = parse_client_file(args.client_file)
        print(f"  Loaded {len(client_df)} client events")
    except Exception as e:
        print(f"Error reading client file: {e}")
        sys.exit(1)
    
    print(f"Reading attacker file: {args.attacker_file}")
    try:
        attacker_df = parse_attacker_file(args.attacker_file)
        print(f"  Loaded {len(attacker_df)} attacker detections")
    except Exception as e:
        print(f"Error reading attacker file: {e}")
        sys.exit(1)
    
    print("\nGenerating comparison plot...")
    plot_comparison(client_df, attacker_df, args.output_file, args.start_time, args.max_time)
    print("Done!")

if __name__ == "__main__":
    main()
