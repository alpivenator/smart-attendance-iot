"""Decode the benchmark record read from the ESP32 metrics partition."""

import argparse
import json
import struct
from pathlib import Path


FORMAT = "<11I5I5I2iI"
SIZE = struct.calcsize(FORMAT)
SAMPLE_OFFSET = 128
SAMPLE_FORMAT = "<4I12B24b12I12BI"
SAMPLE_SIZE = struct.calcsize(SAMPLE_FORMAT)
SAMPLE_LABELS = ("empty", "hand", "person")


def decode_samples(data: bytes) -> list[dict] | None:
    if len(data) < SAMPLE_OFFSET + SAMPLE_SIZE:
        return None
    values = struct.unpack_from(SAMPLE_FORMAT, data, SAMPLE_OFFSET)
    if values[0] != 0x31504D53:
        return None
    if values[1] != 1 or values[2] > 12 or values[3] != 96 * 96 or values[-1] != 0x454E4F44:
        raise ValueError("Sample record is invalid or incomplete")
    results = []
    for index in range(values[2]):
        label = values[4 + index]
        if label >= len(SAMPLE_LABELS):
            raise ValueError("Unknown sample label")
        no_person = values[16 + index * 2]
        person = values[17 + index * 2]
        results.append({
            "label": SAMPLE_LABELS[label],
            "output_int8": [no_person, person],
            "person_model_score": round((person + 128) / 256, 6),
            "latency_us": values[40 + index],
            "invoke_status": values[52 + index],
        })
    return results


def decode(data: bytes) -> dict:
    if len(data) < SIZE:
        raise ValueError(f"Expected at least {SIZE} bytes, got {len(data)}")
    values = struct.unpack_from(FORMAT, data)
    if values[0] != 0x314D4C54 or values[-1] != 0x454E4F44:
        raise ValueError("Benchmark record is absent or incomplete")
    if values[1] != 1 or values[10] > 5:
        raise ValueError("Unsupported benchmark record")
    count = values[10]
    result = {
        "stage": values[2],
        "model_bytes": values[3],
        "arena_capacity_bytes": values[4],
        "arena_used_bytes": values[5],
        "free_internal_heap_before_bytes": values[6],
        "free_internal_heap_after_init_bytes": values[7],
        "free_psram_before_bytes": values[8],
        "free_psram_after_init_bytes": values[9],
        "run_count": count,
        "latency_us": list(values[11:16])[:count],
        "invoke_status": list(values[16:21])[:count],
        "output_int8": [values[21], values[22]],
    }
    samples = decode_samples(data)
    if samples is not None:
        result["sample_results"] = samples
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("partition_dump", type=Path)
    args = parser.parse_args()
    print(json.dumps(decode(args.partition_dump.read_bytes()), indent=2))
