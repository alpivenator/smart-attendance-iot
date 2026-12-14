"""Durable edge event delivery over HTTP."""

from __future__ import annotations

import json
import logging
import sqlite3
import threading
import time
from contextlib import contextmanager
from datetime import datetime, timezone
from pathlib import Path
from typing import Iterator
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen
from uuid import uuid4

from src.counting import CountEvent

logger = logging.getLogger(__name__)


def event_payload(event: CountEvent, device_id: str, *, simulated: bool = True) -> dict:
    return {"event_id": str(uuid4()), "device_id": device_id,
            "event_type": event.event_type,
            "timestamp": datetime.now(timezone.utc).isoformat(),
            "track_id": event.track_id, "total_entered": event.total_entered,
            "total_exited": event.total_exited, "occupancy": event.occupancy,
            "simulated": simulated}


class Outbox:
    def __init__(self, path: str | Path):
        self.path = Path(path)
        self.path.parent.mkdir(parents=True, exist_ok=True)
        with self._connect() as db:
            db.execute("CREATE TABLE IF NOT EXISTS pending_events ("
                       "event_id TEXT PRIMARY KEY, payload TEXT NOT NULL, attempts INTEGER NOT NULL DEFAULT 0)")

    @contextmanager
    def _connect(self) -> Iterator[sqlite3.Connection]:
        db = sqlite3.connect(self.path, timeout=10)
        db.execute("PRAGMA busy_timeout = 10000")
        try:
            yield db
            db.commit()
        except Exception:
            db.rollback()
            raise
        finally:
            db.close()

    def enqueue(self, event: dict) -> None:
        with self._connect() as db:
            db.execute("INSERT OR IGNORE INTO pending_events(event_id, payload) VALUES (?, ?)",
                       (event["event_id"], json.dumps(event, separators=(",", ":"))))

    def pending_count(self) -> int:
        with self._connect() as db:
            return db.execute("SELECT count(*) FROM pending_events").fetchone()[0]

    def flush(self, server_url: str, token: str, timeout: float = 5.0) -> int:
        sent = 0
        with self._connect() as db:
            rows = db.execute("SELECT event_id, payload FROM pending_events ORDER BY rowid").fetchall()
        for event_id, payload in rows:
            request = Request(server_url.rstrip("/") + "/api/events", data=payload.encode(),
                              headers={"Authorization": f"Bearer {token}",
                                       "Content-Type": "application/json"}, method="POST")
            try:
                with urlopen(request, timeout=timeout) as response:
                    if response.status not in (200, 201):
                        break
            except (HTTPError, URLError, OSError) as error:
                logger.warning("Event delivery paused: %s", error)
                with self._connect() as db:
                    db.execute("UPDATE pending_events SET attempts=attempts+1 WHERE event_id=?",
                               (event_id,))
                break
            with self._connect() as db:
                db.execute("DELETE FROM pending_events WHERE event_id=?", (event_id,))
            sent += 1
        return sent


class OutboxWorker:
    def __init__(self, outbox: Outbox, server_url: str, token: str,
                 device_id: str, interval: float = 2.0):
        self.outbox = outbox
        self.server_url = server_url
        self.token = token
        self.device_id = device_id
        self.interval = interval
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None

    def start(self) -> None:
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()

    def _run(self) -> None:
        next_heartbeat = 0.0
        while not self._stop.is_set():
            if time.monotonic() >= next_heartbeat:
                payload = json.dumps({"device_id": self.device_id, "simulated": True}).encode()
                request = Request(self.server_url.rstrip("/") + "/api/heartbeat", data=payload,
                                  headers={"Authorization": f"Bearer {self.token}",
                                           "Content-Type": "application/json"}, method="POST")
                try:
                    with urlopen(request, timeout=5):
                        pass
                except (HTTPError, URLError, OSError) as error:
                    logger.warning("Heartbeat delivery failed: %s", error)
                next_heartbeat = time.monotonic() + 20
            if self.outbox.pending_count():
                self.outbox.flush(self.server_url, self.token)
            self._stop.wait(self.interval)

    def close(self) -> None:
        self._stop.set()
        if self._thread:
            self._thread.join(timeout=6)
