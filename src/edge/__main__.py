"""Generate sample events without Raspberry Pi hardware."""

import argparse
import json
import os
from urllib.request import Request, urlopen

from src.counting import CountEvent

from .events import Outbox, event_payload


def main() -> None:
    parser = argparse.ArgumentParser(description="Simulate an edge counting device")
    parser.add_argument("--server-url", default="http://127.0.0.1:8000")
    parser.add_argument("--device-id", default="sim-laptop")
    parser.add_argument("--outbox", default="data/simulator-outbox.sqlite3")
    parser.add_argument("--events", type=int, default=2)
    args = parser.parse_args()
    token = os.environ.get("SMART_ATTENDANCE_DEVICE_TOKEN")
    if not token:
        raise SystemExit("Set SMART_ATTENDANCE_DEVICE_TOKEN before running the simulator")
    outbox = Outbox(args.outbox)
    heartbeat = Request(args.server_url.rstrip("/") + "/api/heartbeat",
                        data=json.dumps({"device_id": args.device_id, "simulated": True}).encode(),
                        headers={"Authorization": f"Bearer {token}",
                                 "Content-Type": "application/json"}, method="POST")
    try:
        with urlopen(heartbeat, timeout=5):
            pass
    except OSError:
        pass
    entered = exited = 0
    for index in range(args.events):
        event_type = "enter" if index % 2 == 0 else "exit"
        if event_type == "enter":
            entered += 1
        else:
            exited += 1
        event = CountEvent(event_type, index + 1, entered, exited, entered - exited)
        outbox.enqueue(event_payload(event, args.device_id, simulated=True))
    sent = outbox.flush(args.server_url, token)
    print(f"sent={sent} pending={outbox.pending_count()}")


if __name__ == "__main__":
    main()
