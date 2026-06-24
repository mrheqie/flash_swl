# flash_swl Examples

Two self-contained examples using a mock flash driver (RAM buffer) to run on any platform without real hardware.

| Example | File | Description |
|---------|------|-------------|
| Single-sector | [`basic_usage.c`](basic_usage.c) | Minimal store → read → power-loss recovery. Single-sector mode (`MULTI_SECTOR_ROTA_EN=0`). |
| Multi-sector  | [`multi_sector_usage.c`](multi_sector_usage.c) | Full wear-leveling demo: sector rotation, epoch recovery, 4-sector wrap-around. |

## Build & Run

Both examples compile with standard GCC — no MCU or cross-compiler needed:

```bash
# Single-sector example
gcc -o basic_usage basic_usage.c ../flash_swl_src/flash_swl.c -I../flash_swl_src
./basic_usage

# Multi-sector example
gcc -o multi_sector_usage multi_sector_usage.c ../flash_swl_src/flash_swl.c -I../flash_swl_src
./multi_sector_usage
```

## Expected Output

### basic_usage
```
=== Step 1: Store ===
  Store 'Hello from flash_swl!': OK

=== Step 2: Read ===
  Read: 'Hello from flash_swl!' (OK)

=== Step 3: Update (overwrite) ===
  Store 'Updated value! 12345': OK
  Read: 'Updated value! 12345' (OK)

=== Step 4: Simulate power loss ===
  (RAM state discarded, recovering from flash...)
  Recovered: 'Updated value! 12345' (OK)

=== ALL PASSED ===
```

### multi_sector_usage
```
=== Test 1: Basic Store/Read ===
  [PASS] Store succeeds
  [PASS] Epoch initialized to 1
  [PASS] Read succeeds
  [PASS] Data matches

=== Test 2: Trigger Sector Rotation ===
  [PASS] Sector rotated (epoch advanced)

=== Test 3: Power-Loss Recovery ===
  [PASS] Data recovered after power loss
  [PASS] Marker matches
  [PASS] Epoch correctly recovered from flash

=== Test 4: Full Wrap-Around ===
  [PASS] Wrapped through all sectors
  [PASS] Read after full wrap + PL
  [PASS] Data intact after full wrap-around

========================================
  Results: 11 PASS, 0 FAIL, 11 TOTAL
  ALL TESTS PASSED!
========================================
```
