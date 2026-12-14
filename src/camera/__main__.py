"""Read frames from a camera source and report their dimensions."""

import argparse

from . import CameraConfig, open_camera


def main() -> None:
    parser = argparse.ArgumentParser(description="Check a webcam, video, or ESP32-CAM stream")
    parser.add_argument("source", help="Device index, video path, or HTTP MJPEG URL")
    parser.add_argument("--frames", type=int, default=10)
    parser.add_argument("--width", type=int)
    parser.add_argument("--height", type=int)
    parser.add_argument("--fps", type=float)
    parser.add_argument("--timeout", type=float, default=5.0)
    parser.add_argument("--reconnect-delay", type=float, default=2.0)
    args = parser.parse_args()
    source = int(args.source) if args.source.isdigit() else args.source
    config = CameraConfig(source, args.width, args.height, args.fps,
                          args.timeout, args.reconnect_delay)
    with open_camera(config) as camera:
        for index in range(args.frames):
            frame = camera.read()
            if frame is None:
                raise SystemExit(f"No frame received at index {index}")
            print(f"frame {index + 1}: {frame.shape[1]}x{frame.shape[0]}")


if __name__ == "__main__":
    main()
