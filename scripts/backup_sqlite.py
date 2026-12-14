"""Upload a consistent SQLite snapshot through an rclone crypt remote."""

from __future__ import annotations

import argparse
import re
import sqlite3
import subprocess
import tempfile
from contextlib import closing
from datetime import datetime, timezone
from pathlib import Path


def crypt_remote_name(destination: str) -> str:
    name = destination.split(":", 1)[0]
    if not name or ":" not in destination:
        raise ValueError("Destination must be an rclone remote path")
    result = subprocess.run(["rclone", "config", "show", name], check=True,
                            capture_output=True, text=True)
    if not re.search(r"(?m)^type\s*=\s*crypt\s*$", result.stdout):
        raise ValueError("Destination remote must have type crypt")
    return name


def snapshot(database: Path, target: Path) -> None:
    with closing(sqlite3.connect(database)) as source, closing(sqlite3.connect(target)) as copy:
        source.backup(copy)
        if copy.execute("PRAGMA integrity_check").fetchone()[0] != "ok":
            raise RuntimeError("SQLite snapshot failed integrity check")


def backup(database: Path, destination: str) -> str:
    if not database.is_file():
        raise FileNotFoundError(database)
    crypt_remote_name(destination)
    timestamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    target = destination.rstrip("/") + f"/attendance-{timestamp}.sqlite3"
    with tempfile.TemporaryDirectory() as directory:
        temporary = Path(directory) / "snapshot.sqlite3"
        snapshot(database, temporary)
        subprocess.run(["rclone", "copyto", str(temporary), target], check=True)
    return target


def main() -> None:
    parser = argparse.ArgumentParser(description="Back up SQLite to encrypted R2 storage")
    parser.add_argument("database", type=Path)
    parser.add_argument("crypt_remote", help="Configured rclone crypt remote path")
    args = parser.parse_args()
    print(backup(args.database, args.crypt_remote))


if __name__ == "__main__":
    main()
