import unittest
import tempfile
from pathlib import Path
from unittest.mock import Mock

import numpy as np

from src.recognition import FaceMatcher
from src.recognition import Match, recognize_and_record
from src.db import Store


class RecognitionTests(unittest.TestCase):
    def test_known_unknown_and_no_face(self):
        matcher = FaceMatcher(threshold=0.8)
        matcher.gallery[1] = np.array([1.0, 0.0], dtype=np.float32)
        self.assertEqual(matcher.match_descriptor(np.array([1.0, 0.0])).student_id, 1)
        self.assertIsNone(matcher.match_descriptor(np.array([0.0, 1.0])).student_id)
        self.assertIsNone(matcher.match_descriptor(None).student_id)

    def test_enrollment_requires_consent(self):
        matcher = FaceMatcher(threshold=0.8)
        with self.assertRaises(PermissionError):
            matcher.enroll(1, np.zeros((64, 64, 3), dtype=np.uint8), consent=False)

    def test_unknown_face_does_not_create_attendance(self):
        with tempfile.TemporaryDirectory() as directory:
            store = Store(Path(directory) / "test.sqlite3")
            student_id = store.add_student("101", "Volunteer")
            course_id = store.add_course("CSE101", "Course")
            session_id = store.start_session(course_id, "2026-12-08T12:00:00+00:00")
            matcher = Mock()
            matcher.recognize.side_effect = [Match(None, 0.2), Match(student_id, 0.9),
                                              Match(student_id, 0.9)]
            frame = np.zeros((64, 64, 3), dtype=np.uint8)
            for _ in range(3):
                recognize_and_record(frame, matcher, store, session_id,
                                     "2026-12-08T12:01:00+00:00")
            self.assertEqual(len(store.dashboard()["attendance"]), 1)


if __name__ == "__main__":
    unittest.main()
