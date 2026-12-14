"""Camera sources with one frame-reading interface."""

from __future__ import annotations

import logging
import threading
import time
from dataclasses import dataclass
from pathlib import Path
from urllib.request import urlopen

import cv2
import numpy as np

logger = logging.getLogger(__name__)


@dataclass(frozen=True)
class CameraConfig:
    source: int | str | Path
    width: int | None = None
    height: int | None = None
    fps: float | None = None
    timeout: float = 5.0
    reconnect_delay: float = 2.0

    def __post_init__(self) -> None:
        if any(value is not None and value <= 0 for value in (self.width, self.height, self.fps)):
            raise ValueError("Camera width, height, and FPS must be positive")
        if self.timeout <= 0 or self.reconnect_delay < 0:
            raise ValueError("Camera timeout must be positive and reconnect delay nonnegative")


class VideoCaptureSource:
    """Read a webcam or video file through OpenCV."""

    def __init__(self, source: int | str | Path, config: CameraConfig | None = None):
        self.source = str(source) if isinstance(source, Path) else source
        self.config = config or CameraConfig(source)
        self._capture: cv2.VideoCapture | None = None

    def open(self) -> None:
        self._capture = cv2.VideoCapture(self.source)
        if not self._capture.isOpened():
            self.close()
            raise OSError(f"Cannot open camera source: {self.source}")
        if isinstance(self.source, int):
            for property_id, value in ((cv2.CAP_PROP_FRAME_WIDTH, self.config.width),
                                       (cv2.CAP_PROP_FRAME_HEIGHT, self.config.height),
                                       (cv2.CAP_PROP_FPS, self.config.fps)):
                if value is not None:
                    self._capture.set(property_id, value)
        self._capture.set(cv2.CAP_PROP_BUFFERSIZE, 1)

    def read(self) -> np.ndarray | None:
        if self._capture is None:
            raise RuntimeError("Camera source is not open")
        success, frame = self._capture.read()
        return frame if success else None

    def close(self) -> None:
        if self._capture is not None:
            self._capture.release()
            self._capture = None

    def __enter__(self) -> VideoCaptureSource:
        self.open()
        return self

    def __exit__(self, *_: object) -> None:
        self.close()


class MjpegSource:
    """Keep only the newest decoded frame from an HTTP MJPEG stream."""

    def __init__(self, url: str, reconnect_delay: float = 2.0, timeout: float = 5.0):
        if not url.startswith(("http://", "https://")):
            raise ValueError("MJPEG source must use HTTP or HTTPS")
        self.url = url
        self.reconnect_delay = reconnect_delay
        self.timeout = timeout
        self._frame: np.ndarray | None = None
        self._version = 0
        self._read_version = 0
        self._condition = threading.Condition()
        self._stop = threading.Event()
        self._worker: threading.Thread | None = None

    def open(self) -> None:
        if self._worker is not None:
            return
        self._stop.clear()
        self._worker = threading.Thread(target=self._receive, daemon=True)
        self._worker.start()

    def read(self) -> np.ndarray | None:
        if self._worker is None:
            raise RuntimeError("Camera source is not open")
        deadline = time.monotonic() + self.timeout
        with self._condition:
            while self._version == self._read_version and not self._stop.is_set():
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    return None
                self._condition.wait(remaining)
            if self._version == self._read_version:
                return None
            self._read_version = self._version
            return self._frame

    def _receive(self) -> None:
        while not self._stop.is_set():
            try:
                with urlopen(self.url, timeout=self.timeout) as response:
                    buffer = bytearray()
                    while not self._stop.is_set():
                        chunk = response.read1(4096)
                        if not chunk:
                            raise ConnectionError("MJPEG stream ended")
                        buffer.extend(chunk)
                        while True:
                            start = buffer.find(b"\xff\xd8")
                            if start < 0:
                                buffer.clear()
                                break
                            end = buffer.find(b"\xff\xd9", start + 2)
                            if end < 0:
                                if start:
                                    del buffer[:start]
                                break
                            encoded = bytes(buffer[start : end + 2])
                            del buffer[: end + 2]
                            frame = cv2.imdecode(np.frombuffer(encoded, dtype=np.uint8), cv2.IMREAD_COLOR)
                            if frame is not None:
                                with self._condition:
                                    self._frame = frame
                                    self._version += 1
                                    self._condition.notify_all()
                        if len(buffer) > 2_000_000:
                            raise ValueError("MJPEG frame exceeds 2 MB")
            except (OSError, ValueError) as error:
                if not self._stop.is_set():
                    logger.warning("MJPEG connection lost: %s", error)
                    self._stop.wait(self.reconnect_delay)

    def close(self) -> None:
        self._stop.set()
        with self._condition:
            self._condition.notify_all()
        if self._worker is not None:
            self._worker.join(timeout=self.timeout + 0.5)
            self._worker = None
        self._frame = None

    def __enter__(self) -> MjpegSource:
        self.open()
        return self

    def __exit__(self, *_: object) -> None:
        self.close()


def open_camera(source: str | int | Path | CameraConfig) -> VideoCaptureSource | MjpegSource:
    """Select a camera reader from a URL, device index, or video path."""
    config = source if isinstance(source, CameraConfig) else CameraConfig(source)
    source = config.source
    if isinstance(source, str) and source.startswith(("http://", "https://")):
        return MjpegSource(source, config.reconnect_delay, config.timeout)
    return VideoCaptureSource(source, config)
