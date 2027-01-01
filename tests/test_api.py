import tempfile
import threading
import unittest
from pathlib import Path
from uuid import uuid4

from werkzeug.security import generate_password_hash
from werkzeug.serving import make_server

from src.counting import CountEvent
from src.edge import Outbox, event_payload
from src.web.legacy_flask import create_app


class ApiTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.path = Path(self.temporary.name)
        self.app = create_app(self.path / "server.sqlite3", device_token="test-token",
                              admin_password_hash=generate_password_hash("test-password"),
                              secret_key="test-session-key")
        self.client = self.app.test_client()
        self.headers = {"Authorization": "Bearer test-token"}

    def tearDown(self):
        self.temporary.cleanup()

    def test_event_validation_idempotency_and_auth(self):
        event = event_payload(CountEvent("enter", 1, 1, 0, 1), "sim-test")
        self.assertEqual(self.client.post("/api/events", json=event).status_code, 401)
        self.assertEqual(self.client.post("/api/events", json=event, headers=self.headers).status_code, 201)
        self.assertEqual(self.client.post("/api/events", json=event, headers=self.headers).status_code, 200)
        changed = dict(event, occupancy=9)
        self.assertEqual(self.client.post("/api/events", json=changed, headers=self.headers).status_code, 409)
        latest = self.client.get("/api/occupancy", headers=self.headers).json
        self.assertEqual(len(latest), 1)
        self.assertEqual(latest[0]["occupancy"], 1)
        self.assertEqual(latest[0]["simulated"], 1)
        invalid = dict(event, event_id=str(uuid4()), timestamp="2026-01-01T12:00:00")
        self.assertEqual(self.client.post("/api/events", json=invalid, headers=self.headers).status_code, 400)

    def test_attendance_is_unique_per_session(self):
        self.client.post("/login", data={"password": "test-password"})
        with self.client.session_transaction() as user_session:
            csrf = user_session["csrf_token"]
        self.assertEqual(self.client.post("/students", data={"csrf_token": csrf,
            "student_no": "101", "name": "Volunteer"}).status_code, 302)
        self.client.post("/courses", data={"csrf_token": csrf, "code": "CSE101", "name": "Course"})
        self.client.post("/sessions", data={"csrf_token": csrf, "course_id": "1"})
        for _ in range(2):
            self.assertEqual(self.client.post("/attendance", data={"csrf_token": csrf,
                "session_id": "1", "student_id": "1"}).status_code, 302)
        records = self.client.get("/api/attendance").json
        self.assertEqual(len(records), 1)
        self.client.post("/api/heartbeat", json={"device_id": "sim-test", "simulated": True},
                         headers=self.headers)
        self.assertEqual(self.client.get("/").status_code, 200)
        self.assertIn("Simüle".encode(), self.client.get("/").data)
        self.assertIn(b"Volunteer", self.client.get("/").data)
        self.assertEqual(self.client.post("/students/1/edit", data={"csrf_token": csrf,
            "student_no": "101", "name": "Volunteer Updated"}).status_code, 302)
        self.assertEqual(self.client.post("/students/1/delete", data={"csrf_token": csrf}).status_code, 409)
        self.assertEqual(self.client.post("/sessions/1/end", data={"csrf_token": csrf}).status_code, 302)
        self.client.post("/attendance", data={"csrf_token": csrf,
            "session_id": "1", "student_id": "1"})
        self.assertEqual(len(self.client.get("/api/attendance").json), 1)

    def test_outbox_retries_after_connection_failure(self):
        outbox = Outbox(self.path / "outbox.sqlite3")
        event = event_payload(CountEvent("enter", 5, 1, 0, 1), "sim-test")
        outbox.enqueue(event)
        self.assertEqual(outbox.flush("http://127.0.0.1:1", "test-token", timeout=0.1), 0)
        self.assertEqual(outbox.pending_count(), 1)
        server = make_server("127.0.0.1", 0, self.app)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            self.assertEqual(outbox.flush(f"http://127.0.0.1:{server.server_port}", "test-token"), 1)
            self.assertEqual(outbox.pending_count(), 0)
            outbox.enqueue(event)
            self.assertEqual(outbox.flush(f"http://127.0.0.1:{server.server_port}", "test-token"), 1)
            self.assertEqual(len(self.client.get("/api/occupancy", headers=self.headers).json), 1)
        finally:
            server.shutdown()
            thread.join()


if __name__ == "__main__":
    unittest.main()
