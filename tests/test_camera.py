import tempfile
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread

import cv2
import numpy as np

from src.camera import CameraConfig, MjpegSource, VideoCaptureSource, open_camera


class StreamHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/reconnect":
            self.server.requests += 1
            if self.server.requests == 1:
                self.send_response(200)
                self.end_headers()
                return
        image = np.full((24, 32, 3), 120, dtype=np.uint8)
        _, encoded = cv2.imencode(".jpg", image)
        self.send_response(200)
        self.send_header("Content-Type", "multipart/x-mixed-replace; boundary=frame")
        self.end_headers()
        try:
            for _ in range(20):
                self.wfile.write(b"--frame\r\nContent-Type: image/jpeg\r\n\r\n")
                self.wfile.write(encoded.tobytes() + b"\r\n")
                self.wfile.flush()
        except (BrokenPipeError, ConnectionResetError):
            pass

    def log_message(self, *_):
        pass


class CameraTests(unittest.TestCase):
    def test_camera_config_rejects_invalid_values(self):
        with self.assertRaises(ValueError):
            CameraConfig(0, width=0)
        with self.assertRaises(ValueError):
            CameraConfig("http://example.test/stream", timeout=0)

    def test_video_file(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "test.avi"
            writer = cv2.VideoWriter(str(path), cv2.VideoWriter_fourcc(*"MJPG"), 5, (32, 24))
            self.assertTrue(writer.isOpened())
            writer.write(np.full((24, 32, 3), 80, dtype=np.uint8))
            writer.release()
            source = open_camera(path)
            self.assertIsInstance(source, VideoCaptureSource)
            with source:
                self.assertEqual(source.read().shape, (24, 32, 3))
                self.assertIsNone(source.read())

    def test_mjpeg_http(self):
        server = ThreadingHTTPServer(("127.0.0.1", 0), StreamHandler)
        thread = Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            source = open_camera(f"http://127.0.0.1:{server.server_port}/stream")
            self.assertIsInstance(source, MjpegSource)
            with source:
                self.assertEqual(source.read().shape, (24, 32, 3))
        finally:
            server.shutdown()
            server.server_close()
            thread.join()

    def test_mjpeg_reconnect(self):
        server = ThreadingHTTPServer(("127.0.0.1", 0), StreamHandler)
        server.requests = 0
        thread = Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            source = MjpegSource(
                f"http://127.0.0.1:{server.server_port}/reconnect",
                reconnect_delay=0.01,
                timeout=2.0,
            )
            with source:
                self.assertEqual(source.read().shape, (24, 32, 3))
            self.assertGreaterEqual(server.requests, 2)
        finally:
            server.shutdown()
            server.server_close()
            thread.join()
