"""Small, consent-gated face matching prototype for the central server."""

from __future__ import annotations

from dataclasses import dataclass

import cv2
import numpy as np


@dataclass(frozen=True)
class Match:
    student_id: int | None
    score: float


class FaceMatcher:
    def __init__(self, threshold: float):
        if not 0 < threshold < 1:
            raise ValueError("Threshold must be between 0 and 1")
        self.threshold = threshold
        cascade_path = cv2.data.haarcascades + "haarcascade_frontalface_default.xml"
        self.detector = cv2.CascadeClassifier(cascade_path)
        if self.detector.empty():
            raise RuntimeError("OpenCV face detector is unavailable")
        self.hog = cv2.HOGDescriptor((64, 64), (16, 16), (8, 8), (8, 8), 9)
        self.gallery: dict[int, np.ndarray] = {}

    def descriptor(self, frame: np.ndarray) -> np.ndarray | None:
        gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
        faces = self.detector.detectMultiScale(gray, scaleFactor=1.1, minNeighbors=5,
                                                minSize=(40, 40))
        if len(faces) != 1:
            return None
        x, y, width, height = faces[0]
        face = cv2.resize(gray[y:y + height, x:x + width], (64, 64))
        face = cv2.equalizeHist(face)
        descriptor = self.hog.compute(face).reshape(-1).astype(np.float32)
        norm = np.linalg.norm(descriptor)
        return descriptor / norm if norm else None

    def enroll(self, student_id: int, frame: np.ndarray, *, consent: bool) -> bool:
        if not consent:
            raise PermissionError("Volunteer consent is required for enrollment")
        descriptor = self.descriptor(frame)
        if descriptor is None:
            return False
        self.gallery[student_id] = descriptor
        return True

    def match_descriptor(self, descriptor: np.ndarray | None) -> Match:
        if descriptor is None or not self.gallery:
            return Match(None, 0.0)
        scores = ((float(np.dot(descriptor, known)), student_id)
                  for student_id, known in self.gallery.items())
        score, student_id = max(scores)
        return Match(student_id if score >= self.threshold else None, score)

    def recognize(self, frame: np.ndarray) -> Match:
        return self.match_descriptor(self.descriptor(frame))
