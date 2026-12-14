"""Run doorway counting on a camera source."""

import argparse
import os
import time
from pathlib import Path

import cv2

from src.camera import CameraConfig, MjpegSource, open_camera
from src.edge import Outbox, OutboxWorker, event_payload

from .counter import CounterConfig, PersonCounter
from .debug import draw_debug


def main() -> None:
    parser = argparse.ArgumentParser(description="Count motion across a doorway line")
    parser.add_argument("source", help="Device index, video path, or MJPEG URL")
    parser.add_argument("--frames", type=int, default=300)
    parser.add_argument("--roi", nargs=4, type=float, default=(0, 0, 1, 1))
    parser.add_argument("--line", type=float, default=0.5)
    parser.add_argument("--entry-direction", choices=("up", "down"), default="down")
    parser.add_argument("--initial-occupancy", type=int, default=0)
    parser.add_argument("--max-idle-seconds", type=float, default=30.0)
    parser.add_argument("--width", type=int, help="Requested webcam capture width")
    parser.add_argument("--height", type=int, help="Requested webcam capture height")
    parser.add_argument("--fps", type=float, help="Requested webcam capture FPS")
    parser.add_argument("--processing-width", type=int, default=320)
    parser.add_argument("--debug-video", type=Path, help="Write annotated MJPG video (.avi)")
    parser.add_argument("--show", action="store_true", help="Display annotated frames (requires GUI OpenCV)")
    parser.add_argument("--server-url", help="Send count events to this server via a durable outbox")
    parser.add_argument("--device-id", default="sim-laptop")
    parser.add_argument("--outbox", type=Path, default=Path("data/edge-outbox.sqlite3"))
    args = parser.parse_args()
    config = CounterConfig(width=args.processing_width, roi=tuple(args.roi), line=args.line,
                           entry_direction=args.entry_direction,
                           initial_occupancy=args.initial_occupancy)
    counter = PersonCounter(config)
    source = int(args.source) if args.source.isdigit() else args.source
    camera_config = CameraConfig(source, args.width, args.height, args.fps)
    start = time.monotonic()
    last_frame = start
    processed = 0
    writer = None
    worker = None
    outbox = None
    if args.server_url:
        token = os.environ.get("SMART_ATTENDANCE_DEVICE_TOKEN")
        if not token:
            raise SystemExit("Set SMART_ATTENDANCE_DEVICE_TOKEN to send events")
        outbox = Outbox(args.outbox)
        worker = OutboxWorker(outbox, args.server_url, token, args.device_id)
        worker.start()
    try:
        with open_camera(camera_config) as camera:
            while processed < args.frames:
                frame = camera.read()
                if frame is None:
                    if isinstance(source, int) and time.monotonic() - last_frame < args.max_idle_seconds:
                        camera.close()
                        while time.monotonic() - last_frame < args.max_idle_seconds:
                            time.sleep(camera_config.reconnect_delay)
                            try:
                                camera.open()
                                break
                            except OSError:
                                continue
                        else:
                            break
                        continue
                    if isinstance(camera, MjpegSource) and time.monotonic() - last_frame < args.max_idle_seconds:
                        continue
                    break
                last_frame = time.monotonic()
                processing_start = time.monotonic()
                result = counter.process(frame)
                processing_ms = (time.monotonic() - processing_start) * 1000
                processed += 1
                for event in result.events:
                    print(f"{event.event_type} track={event.track_id} occupancy={event.occupancy}")
                    if outbox is not None:
                        outbox.enqueue(event_payload(event, args.device_id, simulated=True))
                if args.debug_video or args.show:
                    fps = processed / max(time.monotonic() - start, 1e-6)
                    view = draw_debug(frame, result, counter.total_entered,
                                      counter.total_exited, fps, processing_ms)
                    if args.debug_video:
                        if writer is None:
                            height, width = view.shape[:2]
                            writer = cv2.VideoWriter(str(args.debug_video),
                                cv2.VideoWriter_fourcc(*"MJPG"), args.fps or 15.0, (width, height))
                            if not writer.isOpened():
                                raise OSError(f"Cannot write debug video: {args.debug_video}")
                        writer.write(view)
                    if args.show:
                        cv2.imshow("Doorway count", view)
                        if cv2.waitKey(1) & 0xFF == ord("q"):
                            break
    finally:
        if worker is not None:
            worker.close()
            outbox.flush(args.server_url, token)
        if writer is not None:
            writer.release()
        if args.show:
            cv2.destroyAllWindows()
    elapsed = time.monotonic() - start
    print(f"frames={processed} fps={processed / elapsed:.2f} "
          f"entered={counter.total_entered} exited={counter.total_exited} "
          f"occupancy={counter.occupancy}")


if __name__ == "__main__":
    main()
