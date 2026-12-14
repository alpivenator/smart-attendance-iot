"""Lightweight motion-based doorway counting."""

from __future__ import annotations

from dataclasses import dataclass
from math import dist

import cv2
import numpy as np


@dataclass(frozen=True)
class CounterConfig:
    width: int = 320
    roi: tuple[float, float, float, float] = (0.0, 0.0, 1.0, 1.0)
    line: float = 0.5
    entry_direction: str = "down"
    min_area: int = 300
    max_track_distance: float = 50.0
    max_missing_frames: int = 8
    line_margin: float = 0.08
    cooldown_frames: int = 8
    initial_occupancy: int = 0

    def __post_init__(self) -> None:
        x1, y1, x2, y2 = self.roi
        if self.width < 32 or not (0 <= x1 < x2 <= 1 and 0 <= y1 < y2 <= 1):
            raise ValueError("Invalid processing width or ROI")
        if not 0 < self.line < 1 or not 0 <= self.line_margin < min(self.line, 1 - self.line):
            raise ValueError("Invalid crossing line or margin")
        if self.entry_direction not in {"down", "up"}:
            raise ValueError("entry_direction must be down or up")
        if (self.min_area <= 0 or self.initial_occupancy < 0
                or self.max_track_distance <= 0 or self.max_missing_frames < 0
                or self.cooldown_frames < 0):
            raise ValueError("Invalid counter configuration")


@dataclass(frozen=True)
class CountEvent:
    event_type: str
    track_id: int
    total_entered: int
    total_exited: int
    occupancy: int


@dataclass(frozen=True)
class CountResult:
    events: list[CountEvent]
    occupancy: int
    motion_mask: np.ndarray
    roi: tuple[int, int, int, int]
    line_y: int
    regions: list[tuple[int, int, int, int]]
    tracks: list[tuple[int, int, int]]


@dataclass
class _Track:
    center: tuple[int, int]
    side: int = 0
    missing: int = 0
    last_crossing_frame: int = -1_000_000


class _LineTracker:
    def __init__(self, config: CounterConfig):
        self.config = config
        self.tracks: dict[int, _Track] = {}
        self.next_id = 1
        self.frame_number = 0
        self.total_entered = 0
        self.total_exited = 0

    @property
    def occupancy(self) -> int:
        return max(0, self.config.initial_occupancy + self.total_entered - self.total_exited)

    def update(self, centers: list[tuple[int, int]], line_y: int, margin: int) -> list[CountEvent]:
        self.frame_number += 1
        candidates = sorted(
            (dist(track.center, center), track_id, index)
            for track_id, track in self.tracks.items()
            for index, center in enumerate(centers)
        )
        matched_tracks: set[int] = set()
        matched_centers: set[int] = set()
        events: list[CountEvent] = []
        for distance, track_id, index in candidates:
            if distance > self.config.max_track_distance:
                break
            if track_id in matched_tracks or index in matched_centers:
                continue
            matched_tracks.add(track_id)
            matched_centers.add(index)
            track = self.tracks[track_id]
            track.center = centers[index]
            track.missing = 0
            side = self._side(centers[index][1], line_y, margin)
            if side and track.side and side != track.side:
                if self.frame_number - track.last_crossing_frame >= self.config.cooldown_frames:
                    direction = "down" if side > track.side else "up"
                    event_type = "enter" if direction == self.config.entry_direction else "exit"
                    if event_type == "enter":
                        self.total_entered += 1
                    else:
                        self.total_exited += 1
                    events.append(CountEvent(event_type, track_id, self.total_entered,
                                             self.total_exited, self.occupancy))
                    track.last_crossing_frame = self.frame_number
            if side:
                track.side = side

        for track_id in list(self.tracks):
            if track_id not in matched_tracks:
                self.tracks[track_id].missing += 1
                if self.tracks[track_id].missing > self.config.max_missing_frames:
                    del self.tracks[track_id]
        for index, center in enumerate(centers):
            if index not in matched_centers:
                self.tracks[self.next_id] = _Track(center, self._side(center[1], line_y, margin))
                self.next_id += 1
        return events

    @staticmethod
    def _side(y: int, line_y: int, margin: int) -> int:
        if y < line_y - margin:
            return -1
        if y > line_y + margin:
            return 1
        return 0


class PersonCounter:
    """Count motion blobs crossing a doorway line without assigning identities."""

    def __init__(self, config: CounterConfig = CounterConfig()):
        self.config = config
        self._background = cv2.createBackgroundSubtractorMOG2(
            history=300, varThreshold=16, detectShadows=False
        )
        self._kernel = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (3, 3))
        self._tracker = _LineTracker(config)

    @property
    def total_entered(self) -> int:
        return self._tracker.total_entered

    @property
    def total_exited(self) -> int:
        return self._tracker.total_exited

    @property
    def occupancy(self) -> int:
        return self._tracker.occupancy

    def process(self, frame: np.ndarray) -> CountResult:
        if frame is None or frame.size == 0:
            raise ValueError("Frame is empty")
        height, width = frame.shape[:2]
        scaled_height = max(1, round(height * self.config.width / width))
        reduced = cv2.resize(frame, (self.config.width, scaled_height), interpolation=cv2.INTER_AREA)
        x1, y1, x2, y2 = self.config.roi
        left, top = int(x1 * self.config.width), int(y1 * scaled_height)
        right, bottom = int(x2 * self.config.width), int(y2 * scaled_height)
        region = reduced[top:bottom, left:right]
        if region.size == 0:
            raise ValueError("ROI is empty at the processing resolution")
        mask = self._background.apply(region)
        mask = cv2.morphologyEx(mask, cv2.MORPH_OPEN, self._kernel)
        mask = cv2.morphologyEx(mask, cv2.MORPH_CLOSE, self._kernel, iterations=2)
        contours, _ = cv2.findContours(mask, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
        centers = []
        boxes = []
        for contour in contours:
            if cv2.contourArea(contour) < self.config.min_area:
                continue
            x, y, w, h = cv2.boundingRect(contour)
            centers.append((x + w // 2, y + h // 2))
            boxes.append((x, y, w, h))
        line_y = round(region.shape[0] * self.config.line)
        margin = round(region.shape[0] * self.config.line_margin)
        events = self._tracker.update(centers, line_y, margin)
        scale_x = width / self.config.width
        scale_y = height / scaled_height
        roi = (round(left * scale_x), round(top * scale_y),
               round(right * scale_x), round(bottom * scale_y))
        regions = [(round((left + x) * scale_x), round((top + y) * scale_y),
                    round(w * scale_x), round(h * scale_y)) for x, y, w, h in boxes]
        tracks = [(track_id, round((left + track.center[0]) * scale_x),
                   round((top + track.center[1]) * scale_y))
                  for track_id, track in self._tracker.tracks.items()]
        return CountResult(events, self._tracker.occupancy, mask, roi,
                           round((top + line_y) * scale_y), regions, tracks)
