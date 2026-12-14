"""Draw counting diagnostics on a copy of the original frame."""

from __future__ import annotations

import cv2
import numpy as np

from .counter import CountResult


def draw_debug(frame: np.ndarray, result: CountResult, entered: int,
               exited: int, fps: float, processing_ms: float) -> np.ndarray:
    view = frame.copy()
    x1, y1, x2, y2 = result.roi
    cv2.rectangle(view, (x1, y1), (x2, y2), (255, 180, 0), 2)
    cv2.line(view, (x1, result.line_y), (x2, result.line_y), (0, 255, 255), 2)
    for x, y, width, height in result.regions:
        cv2.rectangle(view, (x, y), (x + width, y + height), (0, 200, 0), 2)
    for track_id, x, y in result.tracks:
        cv2.circle(view, (x, y), 4, (0, 0, 255), -1)
        cv2.putText(view, f"#{track_id}", (x + 5, y - 5),
                    cv2.FONT_HERSHEY_SIMPLEX, 0.5, (255, 255, 255), 2)
    lines = (f"IN {entered}  OUT {exited}  INSIDE {result.occupancy}",
             f"FPS {fps:.1f}  PROCESS {processing_ms:.1f} ms")
    for index, line in enumerate(lines):
        y = 25 + index * 25
        cv2.putText(view, line, (10, y), cv2.FONT_HERSHEY_SIMPLEX,
                    0.6, (0, 0, 0), 3)
        cv2.putText(view, line, (10, y), cv2.FONT_HERSHEY_SIMPLEX,
                    0.6, (255, 255, 255), 1)
    return view
