import unittest

import numpy as np

from src.counting import CounterConfig, PersonCounter
from src.counting.counter import _LineTracker
from src.counting.debug import draw_debug


class CountingTests(unittest.TestCase):
    def test_enter_once_with_line_jitter(self):
        tracker = _LineTracker(CounterConfig(max_track_distance=50, line_margin=0.05))
        observations = [(15, 20), (15, 40), (15, 49), (15, 51),
                        (15, 60), (15, 61), (15, 59)]
        events = [event for center in observations
                  for event in tracker.update([center], line_y=50, margin=5)]
        self.assertEqual([event.event_type for event in events], ["enter"])
        self.assertEqual(tracker.occupancy, 1)

    def test_reverse_direction_and_track_expiry(self):
        tracker = _LineTracker(CounterConfig(entry_direction="up", max_missing_frames=1))
        events = []
        for y in (80, 60, 40, 20):
            events.extend(tracker.update([(10, y)], 50, 5))
        self.assertEqual([event.event_type for event in events], ["enter"])
        tracker.update([], 50, 5)
        tracker.update([], 50, 5)
        self.assertEqual(len(tracker.tracks), 0)

    def test_wait_at_line_then_return_without_crossing(self):
        tracker = _LineTracker(CounterConfig())
        events = []
        for y in (20, 35, 46, 49, 51, 45, 30, 20):
            events.extend(tracker.update([(10, y)], 50, 8))
        self.assertEqual(events, [])

    def test_two_separate_people_cross(self):
        tracker = _LineTracker(CounterConfig(max_track_distance=25))
        events = []
        for y in (20, 35, 48, 65, 80):
            events.extend(tracker.update([(10, y), (100, y)], 50, 5))
        self.assertEqual([event.event_type for event in events], ["enter", "enter"])
        self.assertEqual(tracker.occupancy, 2)

    def test_motion_pipeline_uses_reduced_roi(self):
        frame = np.zeros((240, 640, 3), dtype=np.uint8)
        counter = PersonCounter(CounterConfig(roi=(0.25, 0.0, 0.75, 1.0), min_area=20))
        for _ in range(5):
            counter.process(frame)
        moving = frame.copy()
        moving[80:140, 290:350] = 255
        result = counter.process(moving)
        self.assertEqual(result.motion_mask.shape, (120, 160))
        self.assertGreater(np.count_nonzero(result.motion_mask), 0)
        self.assertEqual(np.count_nonzero(frame), 0)
        self.assertEqual(result.roi, (160, 0, 480, 240))
        original = moving.copy()
        view = draw_debug(moving, result, counter.total_entered, counter.total_exited,
                          fps=10.0, processing_ms=2.0)
        self.assertEqual(view.shape, moving.shape)
        self.assertTrue(np.array_equal(moving, original))

    def test_motion_pipeline_counts_synthetic_entry_and_exit(self):
        counter = PersonCounter()

        def frame(y=None):
            image = np.full((480, 640, 3), 20, dtype=np.uint8)
            if y is not None:
                image[y:y + 65, 260:345] = 220
            return image

        for _ in range(12):
            counter.process(frame())
        events = []
        for y in range(45, 350, 13):
            events.extend(counter.process(frame(y)).events)
        for _ in range(5):
            counter.process(frame())
        for y in range(350, 45, -13):
            events.extend(counter.process(frame(y)).events)
        self.assertEqual([event.event_type for event in events], ["enter", "exit"])
        self.assertEqual(counter.occupancy, 0)

    def test_touching_motion_regions_merge(self):
        counter = PersonCounter(CounterConfig(min_area=20))
        background = np.zeros((240, 320, 3), dtype=np.uint8)
        for _ in range(12):
            counter.process(background)
        moving = background.copy()
        moving[80:130, 90:120] = 255
        moving[80:130, 120:150] = 255
        result = counter.process(moving)
        self.assertEqual(len(result.regions), 1)


if __name__ == "__main__":
    unittest.main()
