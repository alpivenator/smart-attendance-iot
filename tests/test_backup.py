import sqlite3
import tempfile
import unittest
from contextlib import closing
from pathlib import Path
from unittest.mock import patch

from scripts.backup_sqlite import crypt_remote_name, snapshot


class BackupTests(unittest.TestCase):
    def test_consistent_snapshot(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "source.sqlite3"
            target = Path(directory) / "snapshot.sqlite3"
            with closing(sqlite3.connect(source)) as db:
                db.execute("CREATE TABLE records(value TEXT)")
                db.execute("INSERT INTO records VALUES ('present')")
                db.commit()
            snapshot(source, target)
            with closing(sqlite3.connect(target)) as db:
                self.assertEqual(db.execute("SELECT value FROM records").fetchone()[0], "present")

    @patch("scripts.backup_sqlite.subprocess.run")
    def test_requires_crypt_remote(self, run):
        run.return_value.stdout = "[r2]\ntype = s3\n"
        with self.assertRaises(ValueError):
            crypt_remote_name("r2:bucket/path")
        run.return_value.stdout = "[r2crypt]\ntype = crypt\n"
        self.assertEqual(crypt_remote_name("r2crypt:backups"), "r2crypt")
