# Flush Test Workflow

This document describes the workflow for testing Memcached cache eviction using the `flush_a_class.c` program.

## Overview

The program tests how many key-value pairs need to be inserted into a Memcached slab class before a "detection key" is evicted (flushed) from the cache. This helps understand:
- Slab class capacity
- LRU eviction behavior
- Cache pressure effects

## Workflow Steps

### 1. **Insert Detection Key**
   - A special detection key-value pair is inserted into Memcached
   - The key has a unique prefix (`DETECT_KEY_`) for easy identification
   - Both key and value sizes match the test parameters to ensure same slab class

### 2. **Generate Batch of Random Pairs**
   - Generate `batch_size` random key-value pairs
   - All pairs have the same key/value sizes (targeting same slab class)
   - Insert all pairs into Memcached

### 3. **Test Detection Key Presence**
   - Perform a GET operation on the detection key
   - Check if it still exists in cache
   - Record the result

### 4. **Decision Point**
   - **If detection key is still present:**
     - Continue to Step 2 (insert another batch)
     - Track cumulative number of insertions
   
   - **If detection key is evicted:**
     - Stop the test
     - Report total insertions needed for eviction
     - This indicates approximate slab class capacity

### 5. **Repeat Until Eviction or Limit**
   - Continue inserting batches until:
     - Detection key is evicted (success), OR
     - Maximum number of batches reached, OR
     - User interrupts (Ctrl+C)

## Compilation

```bash
gcc -Wall -o flush_a_class flush_a_class.c -lmemcached -lrt
```

## Usage

### Basic Syntax
```bash
./flush_a_class <key_size> <value_size> <batch_size> [max_batches] [host] [port]
```

### Parameters

| Parameter | Required | Description | Default |
|-----------|----------|-------------|---------|
| `key_size` | Yes | Size of keys in bytes (1-250) | - |
| `value_size` | Yes | Size of values in bytes (1-1048576) | - |
| `batch_size` | Yes | Number of KV pairs per batch | - |
| `max_batches` | No | Maximum batches (0=unlimited) | 1000 |
| `host` | No | Memcached hostname | localhost |
| `port` | No | Memcached port | 11211 |

### Examples

#### Example 1: Small Cache Test
Test with small keys/values, 100 pairs per batch:
```bash
./flush_a_class 20 100 100
```

Expected output:
```
=== Memcached Slab Class Flush Test ===
Server: localhost:11211
Key size: 20 bytes
Value size: 100 bytes
Batch size: 100 pairs

[STEP 1] Inserting detection key-value pair...
  ✓ Detection key inserted successfully

[STEP 2] Starting batch insertions to trigger eviction...

[Batch 1] Inserting 100 random key-value pairs...
  ✓ Detection key STILL PRESENT
[Batch 2] Inserting 100 random key-value pairs...
  ✓ Detection key STILL PRESENT
...
[Batch 15] Inserting 100 random key-value pairs...
  ✗ Detection key EVICTED!

=== Final Statistics ===
✓ EVICTION SUCCESSFUL
  Detection key was evicted after 1500 total insertions (15 batches)
```

#### Example 2: Large Values Test
Test with larger values, 500 pairs per batch, max 50 batches:
```bash
./flush_a_class 30 512 500 50
```

#### Example 3: Unlimited Batches
Run until eviction occurs (no batch limit):
```bash
./flush_a_class 20 256 200 0
```

#### Example 4: Remote Server
Connect to a remote Memcached instance:
```bash
./flush_a_class 20 100 100 1000 192.168.1.100 11211
```

## Output Interpretation

### Success Case
```
✓ EVICTION SUCCESSFUL
  Detection key was evicted after 1500 total insertions (15 batches)
  This indicates the slab class capacity is approximately 1500 items
```
- The detection key was successfully evicted
- Total insertions gives approximate slab class capacity
- Exit code: 0

### No Eviction Case
```
⚠ EVICTION NOT ACHIEVED
  Detection key survived 1000 batches (100000 total insertions)
  Consider:
    - Increasing max_batches (currently: 1000)
    - Increasing batch_size (currently: 100)
    - Checking memcached memory limits
```
- Detection key was not evicted within the limit
- May need to adjust parameters or Memcached configuration
- Exit code: 1

### Interrupted Case
```
⚠ TEST INTERRUPTED
  Detection key was NOT evicted before interruption
```
- User stopped the test with Ctrl+C
- Exit code: 1

## Understanding Results

### Slab Class Capacity
The total number of insertions before eviction indicates:
- **Capacity of the slab class**: How many items fit before LRU eviction occurs
- **Memory allocation**: Related to Memcached's `-m` parameter
- **Item size impact**: Larger items = fewer total items before eviction

### Typical Results

| Value Size | Expected Capacity (1MB memory) |
|------------|-------------------------------|
| 100 bytes  | ~10,000 items |
| 512 bytes  | ~2,000 items |
| 1KB        | ~1,000 items |
| 10KB       | ~100 items |

*Note: Actual capacity depends on Memcached configuration and overhead*

## Prerequisites

1. **Memcached Running**
   ```bash
   memcached -m 64 -p 11211 -u memcache -vv
   ```
   - `-m 64`: 64MB memory limit
   - `-p 11211`: Port 11211
   - `-vv`: Very verbose (optional, for debugging)

2. **Verify Connection**
   ```bash
   telnet localhost 11211
   stats
   ```

3. **Check Slab Classes**
   ```bash
   echo "stats slabs" | nc localhost 11211
   ```

## Advanced Usage

### Find Exact Capacity
Use binary search approach:
1. Start with large batch size to find approximate range
2. Refine with smaller batches for precision

```bash
# Phase 1: Rough estimate (1000 per batch)
./flush_a_class 20 100 1000 100

# Phase 2: Refine (100 per batch)
./flush_a_class 20 100 100 200
```

### Test Different Slab Classes
Test various value sizes to map slab class capacities:

```bash
# Small slab class (~100 bytes)
./flush_a_class 20 100 100

# Medium slab class (~512 bytes)
./flush_a_class 20 512 100

# Large slab class (~2KB)
./flush_a_class 20 2048 50
```

### Continuous Monitoring
Run with unlimited batches and monitor:
```bash
./flush_a_class 20 100 100 0 &
watch -n 1 'echo "stats items" | nc localhost 11211'
```

## Troubleshooting

### Detection Key Never Evicted
**Problem**: Test runs indefinitely without eviction

**Solutions**:
1. Check Memcached memory limit: `echo "stats" | nc localhost 11211 | grep limit_maxbytes`
2. Increase batch_size to insert more items per iteration
3. Verify key/value sizes match your target slab class
4. Ensure Memcached is not too large relative to test size

### Connection Failed
**Problem**: Cannot connect to Memcached

**Solutions**:
1. Verify Memcached is running: `ps aux | grep memcached`
2. Check port is correct: `netstat -tulpn | grep 11211`
3. Test with telnet: `telnet localhost 11211`

### Slow Insertion Rate
**Problem**: Insertions take too long

**Solutions**:
1. Increase batch_size for larger chunks
2. Reduce value_size if not necessary
3. Check network latency (if remote server)
4. Use local Memcached instance for testing

## Related Tools

- **insert_at_rate.c**: Insert at controlled rate
- **busy_checking_a_key.c**: Monitor key residence time
- **client_access.c**: Simulate client access patterns

## Notes

- All key-value pairs target the same slab class (based on value size)
- Detection key uses prefix `DETECT_KEY_` for identification
- LRU eviction policy means oldest items (detection key) evicted first
- Test assumes empty/fresh Memcached instance for accurate results
- Results may vary with concurrent access to Memcached

## Example Output (Complete Run)

```
=== Memcached Slab Class Flush Test ===
Server: localhost:11211
Key size: 20 bytes
Value size: 100 bytes
Batch size: 100 pairs
Max batches: 1000

Connected successfully!

[STEP 1] Inserting detection key-value pair...
  Detection Key: DETECT_KEY_1732204800XXXXXXXXXXXXXXX
  Detection Value: DDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDD... (length: 100)
  ✓ Detection key inserted successfully

[STEP 2] Starting batch insertions to trigger eviction...

[Batch 1] Inserting 100 random key-value pairs...
  Inserted: 100 successful, 0 failed
  ✓ Detection key STILL PRESENT
  Total insertions so far: 100

[Batch 2] Inserting 100 random key-value pairs...
  Inserted: 100 successful, 0 failed
  ✓ Detection key STILL PRESENT
  Total insertions so far: 200

...

[Batch 15] Inserting 100 random key-value pairs...
  Inserted: 100 successful, 0 failed
  ✗ Detection key EVICTED!
  Total insertions to eviction: 1500

=== Final Statistics ===
Total batches processed: 15
Total insertions: 1500
Successful insertions: 1500
Failed insertions: 0
Success rate: 100.00%
Elapsed time: 2.35 seconds
Average insertion rate: 638.30 ops/sec

✓ EVICTION SUCCESSFUL
  Detection key was evicted after 1500 total insertions (15 batches)
  This indicates the slab class capacity is approximately 1500 items
```
