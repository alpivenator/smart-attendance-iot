"""Try face matching on consented local images without storing templates."""

import argparse
from pathlib import Path

import cv2

from .matcher import FaceMatcher


def image(path: Path):
    frame = cv2.imread(str(path))
    if frame is None:
        raise OSError(f"Cannot read image: {path}")
    return frame


def main() -> None:
    parser = argparse.ArgumentParser(description="Local volunteer face-matching prototype")
    parser.add_argument("--enroll", action="append", nargs=2, metavar=("STUDENT_ID", "IMAGE"),
                        required=True)
    parser.add_argument("--query", type=Path, required=True)
    parser.add_argument("--threshold", type=float, required=True,
                        help="Calibrated cosine threshold between 0 and 1")
    parser.add_argument("--consent", action="store_true",
                        help="Confirm every enrolled volunteer consented to this local test")
    args = parser.parse_args()
    if not args.consent:
        raise SystemExit("Use --consent only after each volunteer has agreed to this test")
    matcher = FaceMatcher(args.threshold)
    for student_id, path in args.enroll:
        if not matcher.enroll(int(student_id), image(Path(path)), consent=True):
            raise SystemExit(f"Expected exactly one detectable face in {path}")
    result = matcher.recognize(image(args.query))
    print(f"student_id={result.student_id if result.student_id is not None else 'unknown'} "
          f"score={result.score:.3f}")


if __name__ == "__main__":
    main()
