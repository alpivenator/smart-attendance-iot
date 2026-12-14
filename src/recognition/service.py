"""Keep recognition decisions separate from physical count events."""

from __future__ import annotations

import numpy as np

from src.db import Store

from .matcher import FaceMatcher, Match


def recognize_and_record(frame: np.ndarray, matcher: FaceMatcher, store: Store,
                         session_id: int, timestamp: str) -> Match:
    match = matcher.recognize(frame)
    if match.student_id is not None:
        store.record_attendance(session_id, match.student_id, timestamp, "face-prototype")
    return match
