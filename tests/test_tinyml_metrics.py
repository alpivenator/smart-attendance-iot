import struct
import unittest

from firmware.esp32_cam.tinyml_benchmark.read_metrics import decode


class BenchmarkMetricsTests(unittest.TestCase):
    def test_completed_record(self):
        raw = struct.pack(
            "<11I5I5I2iI",
            0x314D4C54, 1, 5, 300568, 196608, 150000,
            200000, 180000, 4000000, 3800000, 2,
            380000, 390000, 0, 0, 0,
            0, 0, 0, 0, 0,
            -86, 86, 0x454E4F44,
        )
        result = decode(raw + bytes(4096 - len(raw)))
        self.assertEqual(result["latency_us"], [380000, 390000])
        self.assertEqual(result["output_int8"], [-86, 86])

    def test_missing_record(self):
        with self.assertRaisesRegex(ValueError, "absent"):
            decode(bytes(4096))

    def test_sample_record(self):
        base = struct.pack(
            "<11I5I5I2iI",
            0x314D4C54, 1, 5, 300568, 196608, 98776,
            286560, 286560, 4192024, 3995412, 1,
            784170, 0, 0, 0, 0,
            0, 0, 0, 0, 0,
            -86, 86, 0x454E4F44,
        )
        labels = [0, 1, 2] + [0] * 9
        outputs = [-10, 10, -20, 20, -30, 30] + [0] * 18
        times = [100, 200, 300] + [0] * 9
        statuses = [0] * 12
        sample = struct.pack(
            "<4I12B24b12I12BI",
            0x31504D53, 1, 3, 96 * 96,
            *labels, *outputs, *times, *statuses, 0x454E4F44,
        )
        raw = bytearray(4096)
        raw[:len(base)] = base
        raw[128:128 + len(sample)] = sample
        result = decode(raw)
        self.assertEqual([row["label"] for row in result["sample_results"]],
                         ["empty", "hand", "person"])
        self.assertEqual(result["sample_results"][1]["output_int8"], [-20, 20])
        self.assertEqual(result["sample_results"][2]["latency_us"], 300)


if __name__ == "__main__":
    unittest.main()
