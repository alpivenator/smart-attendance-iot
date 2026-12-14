"""SQLite storage for attendance and physical count events."""

from __future__ import annotations

import sqlite3
from contextlib import contextmanager
from pathlib import Path
from typing import Iterator


SCHEMA = """
CREATE TABLE IF NOT EXISTS students (
    id INTEGER PRIMARY KEY,
    student_no TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS courses (
    id INTEGER PRIMARY KEY,
    code TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS sessions (
    id INTEGER PRIMARY KEY,
    course_id INTEGER NOT NULL REFERENCES courses(id),
    started_at TEXT NOT NULL,
    ended_at TEXT
);
CREATE TABLE IF NOT EXISTS attendance (
    id INTEGER PRIMARY KEY,
    session_id INTEGER NOT NULL REFERENCES sessions(id),
    student_id INTEGER NOT NULL REFERENCES students(id),
    recorded_at TEXT NOT NULL,
    source TEXT NOT NULL,
    UNIQUE(session_id, student_id)
);
CREATE TABLE IF NOT EXISTS devices (
    device_id TEXT PRIMARY KEY,
    last_seen_at TEXT NOT NULL,
    simulated INTEGER NOT NULL DEFAULT 0 CHECK(simulated IN (0, 1))
);
CREATE TABLE IF NOT EXISTS events (
    event_id TEXT PRIMARY KEY,
    device_id TEXT NOT NULL REFERENCES devices(device_id),
    event_type TEXT NOT NULL CHECK(event_type IN ('enter', 'exit')),
    timestamp TEXT NOT NULL,
    track_id INTEGER NOT NULL,
    total_entered INTEGER NOT NULL,
    total_exited INTEGER NOT NULL,
    occupancy INTEGER NOT NULL,
    simulated INTEGER NOT NULL DEFAULT 0 CHECK(simulated IN (0, 1))
);
CREATE INDEX IF NOT EXISTS idx_events_device_time ON events(device_id, timestamp);
"""


class Store:
    def __init__(self, path: str | Path):
        self.path = Path(path)
        self.path.parent.mkdir(parents=True, exist_ok=True)
        with self.connect() as db:
            db.executescript(SCHEMA)

    @contextmanager
    def connect(self) -> Iterator[sqlite3.Connection]:
        db = sqlite3.connect(self.path, timeout=10)
        db.row_factory = sqlite3.Row
        db.execute("PRAGMA foreign_keys = ON")
        db.execute("PRAGMA busy_timeout = 10000")
        try:
            yield db
            db.commit()
        except Exception:
            db.rollback()
            raise
        finally:
            db.close()

    def add_student(self, student_no: str, name: str) -> int:
        with self.connect() as db:
            return db.execute("INSERT INTO students(student_no, name) VALUES (?, ?)",
                              (student_no, name)).lastrowid

    def update_student(self, student_id: int, student_no: str, name: str) -> bool:
        with self.connect() as db:
            result = db.execute("UPDATE students SET student_no=?, name=? WHERE id=?",
                                (student_no, name, student_id))
            return result.rowcount == 1

    def delete_student(self, student_id: int) -> bool:
        with self.connect() as db:
            result = db.execute("DELETE FROM students WHERE id=?", (student_id,))
            return result.rowcount == 1

    def add_course(self, code: str, name: str) -> int:
        with self.connect() as db:
            return db.execute("INSERT INTO courses(code, name) VALUES (?, ?)",
                              (code, name)).lastrowid

    def start_session(self, course_id: int, timestamp: str) -> int:
        with self.connect() as db:
            return db.execute("INSERT INTO sessions(course_id, started_at) VALUES (?, ?)",
                              (course_id, timestamp)).lastrowid

    def end_session(self, session_id: int, timestamp: str) -> bool:
        with self.connect() as db:
            result = db.execute("UPDATE sessions SET ended_at=? WHERE id=? AND ended_at IS NULL",
                                (timestamp, session_id))
            return result.rowcount == 1

    def record_attendance(self, session_id: int, student_id: int,
                          timestamp: str, source: str) -> bool:
        with self.connect() as db:
            result = db.execute(
                "INSERT OR IGNORE INTO attendance(session_id, student_id, recorded_at, source) "
                "SELECT ?, ?, ?, ? WHERE EXISTS "
                "(SELECT 1 FROM sessions WHERE id=? AND ended_at IS NULL)",
                (session_id, student_id, timestamp, source, session_id))
            return result.rowcount == 1

    def heartbeat(self, device_id: str, timestamp: str, simulated: bool) -> None:
        with self.connect() as db:
            db.execute("INSERT INTO devices(device_id, last_seen_at, simulated) VALUES (?, ?, ?) "
                       "ON CONFLICT(device_id) DO UPDATE SET last_seen_at=excluded.last_seen_at, "
                       "simulated=excluded.simulated", (device_id, timestamp, int(simulated)))

    def add_event(self, event: dict, simulated: bool) -> bool:
        with self.connect() as db:
            db.execute("INSERT INTO devices(device_id, last_seen_at, simulated) VALUES (?, ?, ?) "
                       "ON CONFLICT(device_id) DO UPDATE SET last_seen_at=excluded.last_seen_at, "
                       "simulated=excluded.simulated",
                       (event["device_id"], event["timestamp"], int(simulated)))
            result = db.execute(
                "INSERT OR IGNORE INTO events(event_id, device_id, event_type, timestamp, track_id, "
                "total_entered, total_exited, occupancy, simulated) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
                (event["event_id"], event["device_id"], event["event_type"], event["timestamp"],
                 event["track_id"], event["total_entered"], event["total_exited"],
                 event["occupancy"], int(simulated)))
            return result.rowcount == 1

    def get_event(self, event_id: str) -> dict | None:
        with self.connect() as db:
            row = db.execute("SELECT * FROM events WHERE event_id=?", (event_id,)).fetchone()
            return dict(row) if row else None

    def dashboard(self) -> dict:
        with self.connect() as db:
            def rows(query: str) -> list[dict]:
                return [dict(row) for row in db.execute(query)]

            students = rows("SELECT * FROM students ORDER BY name")
            courses = rows("SELECT * FROM courses ORDER BY code")
            sessions = rows("SELECT s.*, c.code AS course_code, c.name AS course_name, "
                            "(SELECT count(*) FROM attendance a WHERE a.session_id=s.id) AS present "
                            "FROM sessions s JOIN courses c ON c.id=s.course_id ORDER BY s.id DESC")
            attendance = rows("SELECT a.*, st.student_no, st.name, c.code AS course_code "
                              "FROM attendance a JOIN students st ON st.id=a.student_id "
                              "JOIN sessions s ON s.id=a.session_id JOIN courses c ON c.id=s.course_id "
                              "ORDER BY a.id DESC LIMIT 100")
            devices = rows("SELECT * FROM devices ORDER BY device_id")
            latest = rows("SELECT e.* FROM events e JOIN "
                          "(SELECT device_id, max(rowid) AS last_id FROM events GROUP BY device_id) x "
                          "ON e.rowid=x.last_id ORDER BY e.device_id")
            events = rows("SELECT * FROM events ORDER BY rowid DESC LIMIT 100")
        return {"students": students, "courses": courses, "sessions": sessions,
                "attendance": attendance, "devices": devices, "latest": latest,
                "events": events}
