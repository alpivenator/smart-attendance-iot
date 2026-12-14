"""Repository protocol and in-memory mock implementation for the web skeleton."""

from __future__ import annotations

import csv
import io
from datetime import date, datetime, timedelta
from typing import Protocol
from uuid import uuid4

from src.web.schemas import (
    AttendanceRecord,
    AttendanceSession,
    AttendanceStatus,
    CalendarDay,
    Course,
    Student,
    TrendPoint,
    TrendSeries,
    get_status_label_tr,
)

_WEEKDAY_SHORT_TR = ["Pzt", "Sal", "Çar", "Per", "Cum", "Cmt", "Paz"]
_MONTH_SHORT_TR = [
    "",
    "Oca",
    "Şub",
    "Mar",
    "Nis",
    "May",
    "Haz",
    "Tem",
    "Ağu",
    "Eyl",
    "Eki",
    "Kas",
    "Ara",
]


class AttendanceRepository(Protocol):
    """Abstraction layer separating web routes from the underlying storage engine."""

    def list_courses(self) -> list[Course]: ...

    def get_course(self, course_id: str) -> Course | None: ...

    def list_sessions(
        self,
        course_code: str | None = None,
        session_date: date | None = None,
    ) -> list[AttendanceSession]: ...

    def get_session(self, session_id: str) -> AttendanceSession | None: ...

    def get_featured_session(self) -> AttendanceSession | None: ...

    def start_session(self, course_id: str) -> AttendanceSession: ...

    def close_session(self, session_id: str) -> AttendanceSession | None: ...

    def list_records(
        self,
        session_id: str | None = None,
        course_code: str | None = None,
        status: AttendanceStatus | None = None,
        session_date: date | None = None,
    ) -> list[AttendanceRecord]: ...

    def record_attendance(
        self,
        session_id: str,
        student_number: str,
        status: AttendanceStatus = AttendanceStatus.present,
        confidence: float | None = None,
        recorded_at: str | None = None,
    ) -> tuple[AttendanceRecord, bool]: ...

    def list_students(self, query: str | None = None) -> list[Student]: ...

    def create_student(
        self,
        student_number: str,
        full_name: str,
        email: str,
        course_code: str = "BLG-201",
        has_face_encoding: bool = False,
    ) -> Student: ...

    def get_trend_series(self, range_key: str = "1m") -> TrendSeries: ...

    def get_calendar_days(self, selected_date: date | None = None) -> list[CalendarDay]: ...

    def export_session_csv(self, session_id: str) -> str | None: ...


def _compute_initials(full_name: str) -> str:
    """Compute up to 2 uppercase initials from a full name."""
    parts = [part for part in full_name.strip().split() if part]
    if not parts:
        return "ÖĞ"
    if len(parts) == 1:
        return parts[0][:2].upper()
    return f"{parts[0][0]}{parts[-1][0]}".upper()


def _format_short_date_tr(target_date: date) -> str:
    """Format a date as e.g. '14 Ara' in Turkish."""
    return f"{target_date.day:02d} {_MONTH_SHORT_TR[target_date.month]}"


class MockAttendanceRepository:
    """In-memory mock repository with single-source-of-truth Turkish sample data."""

    def __init__(self) -> None:
        today = date.today()

        self._courses: list[Course] = [
            Course(
                id="crs-blg201",
                code="BLG-201",
                name="Bilgisayar Programlama",
                semester="Güz Dönemi",
                enrolled_count=0,
                instructor="Dr. Ahmet Yılmaz",
            ),
            Course(
                id="crs-blg302",
                code="BLG-302",
                name="Veri Yapıları ve Algoritmalar",
                semester="Güz Dönemi",
                enrolled_count=0,
                instructor="Dr. Ahmet Yılmaz",
            ),
            Course(
                id="crs-eem204",
                code="EEM-204",
                name="Sayısal Sistemler",
                semester="Güz Dönemi",
                enrolled_count=0,
                instructor="Dr. Ahmet Yılmaz",
            ),
        ]

        # 16 students: BLG-201 -> 12, BLG-302 -> 10, EEM-204 -> 8
        self._students: list[Student] = [
            Student(
                id="stu-01",
                student_number="230101001",
                full_name="Ali Yılmaz",
                initials="AY",
                email="ali.yilmaz@ogr.edu.tr",
                course_codes=["BLG-201", "EEM-204"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
            Student(
                id="stu-02",
                student_number="230101002",
                full_name="Elif Demir",
                initials="ED",
                email="elif.demir@ogr.edu.tr",
                course_codes=["BLG-201", "BLG-302"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
            Student(
                id="stu-03",
                student_number="230101003",
                full_name="Can Kaya",
                initials="CK",
                email="can.kaya@ogr.edu.tr",
                course_codes=["BLG-201", "BLG-302"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
            Student(
                id="stu-04",
                student_number="230101004",
                full_name="Merve Kılıç",
                initials="MK",
                email="merve.kilic@ogr.edu.tr",
                course_codes=["BLG-201"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
            Student(
                id="stu-05",
                student_number="230101005",
                full_name="Ömer Şen",
                initials="ÖŞ",
                email="omer.sen@ogr.edu.tr",
                course_codes=["BLG-201", "BLG-302"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
            Student(
                id="stu-06",
                student_number="230101006",
                full_name="Zeynep Aydın",
                initials="ZA",
                email="zeynep.aydin@ogr.edu.tr",
                course_codes=["BLG-201", "EEM-204"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
            Student(
                id="stu-07",
                student_number="230101007",
                full_name="Burak Çelik",
                initials="BÇ",
                email="burak.celik@ogr.edu.tr",
                course_codes=["BLG-201", "BLG-302"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
            Student(
                id="stu-08",
                student_number="230101008",
                full_name="Selin Koç",
                initials="SK",
                email="selin.koc@ogr.edu.tr",
                course_codes=["BLG-201", "EEM-204"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
            Student(
                id="stu-09",
                student_number="230101009",
                full_name="Emre Arslan",
                initials="EA",
                email="emre.arslan@ogr.edu.tr",
                course_codes=["BLG-201", "BLG-302"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
            Student(
                id="stu-10",
                student_number="230101010",
                full_name="Deniz Aksoy",
                initials="DA",
                email="deniz.aksoy@ogr.edu.tr",
                course_codes=["BLG-201", "EEM-204"],
                attendance_rate=100,
                has_face_encoding=False,
            ),
            Student(
                id="stu-11",
                student_number="230101011",
                full_name="Kerem Özkan",
                initials="KÖ",
                email="kerem.ozkan@ogr.edu.tr",
                course_codes=["BLG-201", "EEM-204"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
            Student(
                id="stu-12",
                student_number="230101012",
                full_name="İrem Polat",
                initials="İP",
                email="irem.polat@ogr.edu.tr",
                course_codes=["BLG-201", "BLG-302"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
            Student(
                id="stu-13",
                student_number="230101013",
                full_name="Tarık Erdoğan",
                initials="TE",
                email="tarik.erdogan@ogr.edu.tr",
                course_codes=["BLG-302", "EEM-204"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
            Student(
                id="stu-14",
                student_number="230101014",
                full_name="Nisa Kurt",
                initials="NK",
                email="nisa.kurt@ogr.edu.tr",
                course_codes=["BLG-302", "EEM-204"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
            Student(
                id="stu-15",
                student_number="230101015",
                full_name="Yusuf Doğan",
                initials="YD",
                email="yusuf.dogan@ogr.edu.tr",
                course_codes=["BLG-302"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
            Student(
                id="stu-16",
                student_number="230101016",
                full_name="Ece Şahin",
                initials="EŞ",
                email="ece.sahin@ogr.edu.tr",
                course_codes=["BLG-302", "EEM-204"],
                attendance_rate=100,
                has_face_encoding=True,
            ),
        ]

        self._sessions: list[AttendanceSession] = [
            AttendanceSession(
                id="ses-blg201-live",
                course_id="crs-blg201",
                course_code="BLG-201",
                course_name="Bilgisayar Programlama",
                session_date=today,
                started_at="10:10",
                ended_at=None,
                is_active=True,
                enrolled_count=0,
                present_count=0,
                late_count=0,
                excused_count=0,
                absent_count=0,
            ),
            AttendanceSession(
                id="ses-blg302-today",
                course_id="crs-blg302",
                course_code="BLG-302",
                course_name="Veri Yapıları ve Algoritmalar",
                session_date=today,
                started_at="08:30",
                ended_at="10:00",
                is_active=False,
                enrolled_count=0,
                present_count=0,
                late_count=0,
                excused_count=0,
                absent_count=0,
            ),
            AttendanceSession(
                id="ses-eem204-prev1",
                course_id="crs-eem204",
                course_code="EEM-204",
                course_name="Sayısal Sistemler",
                session_date=today - timedelta(days=1),
                started_at="13:30",
                ended_at="15:00",
                is_active=False,
                enrolled_count=0,
                present_count=0,
                late_count=0,
                excused_count=0,
                absent_count=0,
            ),
            AttendanceSession(
                id="ses-blg201-prev2",
                course_id="crs-blg201",
                course_code="BLG-201",
                course_name="Bilgisayar Programlama",
                session_date=today - timedelta(days=2),
                started_at="10:15",
                ended_at="11:45",
                is_active=False,
                enrolled_count=0,
                present_count=0,
                late_count=0,
                excused_count=0,
                absent_count=0,
            ),
            AttendanceSession(
                id="ses-blg302-prev3",
                course_id="crs-blg302",
                course_code="BLG-302",
                course_name="Veri Yapıları ve Algoritmalar",
                session_date=today - timedelta(days=3),
                started_at="09:00",
                ended_at="10:30",
                is_active=False,
                enrolled_count=0,
                present_count=0,
                late_count=0,
                excused_count=0,
                absent_count=0,
            ),
            AttendanceSession(
                id="ses-eem204-prev4",
                course_id="crs-eem204",
                course_code="EEM-204",
                course_name="Sayısal Sistemler",
                session_date=today - timedelta(days=4),
                started_at="13:30",
                ended_at="15:00",
                is_active=False,
                enrolled_count=0,
                present_count=0,
                late_count=0,
                excused_count=0,
                absent_count=0,
            ),
        ]

        # Complete per-student records for every session so table rows always match session KPIs
        session_entries: dict[str, dict[str, tuple[AttendanceStatus, str | None, float | None]]] = {
            "ses-blg201-live": {
                "stu-01": (AttendanceStatus.present, "10:15", 0.96),
                "stu-02": (AttendanceStatus.present, "10:18", 0.94),
                "stu-03": (AttendanceStatus.late, "10:26", 0.91),
                "stu-04": (AttendanceStatus.present, "10:16", 0.97),
                "stu-05": (AttendanceStatus.excused, "10:10", None),
                "stu-06": (AttendanceStatus.present, "10:14", 0.98),
                "stu-07": (AttendanceStatus.absent, None, None),
                "stu-08": (AttendanceStatus.absent, None, None),
                "stu-09": (AttendanceStatus.present, "10:19", 0.93),
                "stu-10": (AttendanceStatus.present, "10:21", 0.90),
                "stu-11": (AttendanceStatus.present, "10:13", 0.95),
                "stu-12": (AttendanceStatus.late, "10:28", 0.92),
            },
            "ses-blg302-today": {
                "stu-02": (AttendanceStatus.present, "08:34", 0.95),
                "stu-03": (AttendanceStatus.late, "08:42", 0.91),
                "stu-05": (AttendanceStatus.excused, "08:30", None),
                "stu-07": (AttendanceStatus.absent, None, None),
                "stu-09": (AttendanceStatus.present, "08:36", 0.94),
                "stu-12": (AttendanceStatus.present, "08:32", 0.97),
                "stu-13": (AttendanceStatus.present, "08:35", 0.93),
                "stu-14": (AttendanceStatus.present, "08:37", 0.96),
                "stu-15": (AttendanceStatus.absent, None, None),
                "stu-16": (AttendanceStatus.present, "08:31", 0.95),
            },
            "ses-eem204-prev1": {
                "stu-01": (AttendanceStatus.present, "13:33", 0.97),
                "stu-06": (AttendanceStatus.present, "13:32", 0.98),
                "stu-08": (AttendanceStatus.present, "13:34", 0.95),
                "stu-10": (AttendanceStatus.absent, None, None),
                "stu-11": (AttendanceStatus.present, "13:35", 0.94),
                "stu-13": (AttendanceStatus.late, "13:44", 0.91),
                "stu-14": (AttendanceStatus.present, "13:31", 0.96),
                "stu-16": (AttendanceStatus.excused, "13:30", None),
            },
            "ses-blg201-prev2": {
                "stu-01": (AttendanceStatus.present, "10:17", 0.96),
                "stu-02": (AttendanceStatus.present, "10:18", 0.94),
                "stu-03": (AttendanceStatus.excused, "10:15", None),
                "stu-04": (AttendanceStatus.present, "10:19", 0.95),
                "stu-05": (AttendanceStatus.present, "10:20", 0.93),
                "stu-06": (AttendanceStatus.present, "10:16", 0.98),
                "stu-07": (AttendanceStatus.absent, None, None),
                "stu-08": (AttendanceStatus.present, "10:21", 0.94),
                "stu-09": (AttendanceStatus.late, "10:29", 0.90),
                "stu-10": (AttendanceStatus.absent, None, None),
                "stu-11": (AttendanceStatus.present, "10:17", 0.93),
                "stu-12": (AttendanceStatus.present, "10:16", 0.96),
            },
            "ses-blg302-prev3": {
                "stu-02": (AttendanceStatus.present, "09:03", 0.95),
                "stu-03": (AttendanceStatus.present, "09:05", 0.92),
                "stu-05": (AttendanceStatus.present, "09:04", 0.94),
                "stu-07": (AttendanceStatus.late, "09:16", 0.89),
                "stu-09": (AttendanceStatus.present, "09:02", 0.95),
                "stu-12": (AttendanceStatus.present, "09:01", 0.97),
                "stu-13": (AttendanceStatus.absent, None, None),
                "stu-14": (AttendanceStatus.present, "09:06", 0.94),
                "stu-15": (AttendanceStatus.excused, "09:00", None),
                "stu-16": (AttendanceStatus.present, "09:03", 0.96),
            },
            "ses-eem204-prev4": {
                "stu-01": (AttendanceStatus.present, "13:32", 0.96),
                "stu-06": (AttendanceStatus.present, "13:31", 0.98),
                "stu-08": (AttendanceStatus.present, "13:35", 0.95),
                "stu-10": (AttendanceStatus.late, "13:45", 0.90),
                "stu-11": (AttendanceStatus.present, "13:34", 0.94),
                "stu-13": (AttendanceStatus.present, "13:33", 0.93),
                "stu-14": (AttendanceStatus.absent, None, None),
                "stu-16": (AttendanceStatus.present, "13:36", 0.95),
            },
        }

        students_by_id = {s.id: s for s in self._students}
        self._records: list[AttendanceRecord] = []
        rec_seq = 1
        for session in self._sessions:
            entries = session_entries[session.id]
            for student in self._students:
                if session.course_code not in student.course_codes:
                    continue
                rec_status, rec_time, rec_conf = entries[student.id]
                self._records.append(
                    AttendanceRecord(
                        id=f"rec-{rec_seq:03d}",
                        session_id=session.id,
                        student_id=student.id,
                        student_number=student.student_number,
                        student_name=student.full_name,
                        student_initials=student.initials,
                        course_code=session.course_code,
                        recorded_at=rec_time,
                        status=rec_status,
                        attendance_rate=students_by_id[student.id].attendance_rate,
                        confidence=rec_conf,
                    )
                )
                rec_seq += 1

        self._recompute_metrics()

    def _recompute_metrics(self) -> None:
        """Synchronize all course, student, record, and session counts from source lists."""
        for course in self._courses:
            course.enrolled_count = sum(
                1 for student in self._students if course.code in student.course_codes
            )

        records_by_student: dict[str, list[AttendanceRecord]] = {}
        records_by_session: dict[str, list[AttendanceRecord]] = {}
        for record in self._records:
            records_by_student.setdefault(record.student_id, []).append(record)
            records_by_session.setdefault(record.session_id, []).append(record)

        student_rates: dict[str, int] = {}
        for student in self._students:
            stu_records = records_by_student.get(student.id, [])
            if not stu_records:
                rate = 100
            else:
                attended = sum(
                    1
                    for r in stu_records
                    if r.status in (AttendanceStatus.present, AttendanceStatus.late)
                )
                rate = round((attended / len(stu_records)) * 100)
            student.attendance_rate = rate
            student_rates[student.id] = rate

        for record in self._records:
            if record.student_id in student_rates:
                record.attendance_rate = student_rates[record.student_id]

        for session in self._sessions:
            ses_records = records_by_session.get(session.id, [])
            session.present_count = sum(
                1 for r in ses_records if r.status == AttendanceStatus.present
            )
            session.late_count = sum(
                1 for r in ses_records if r.status == AttendanceStatus.late
            )
            session.excused_count = sum(
                1 for r in ses_records if r.status == AttendanceStatus.excused
            )
            session.absent_count = sum(
                1 for r in ses_records if r.status == AttendanceStatus.absent
            )
            session.enrolled_count = len(ses_records)

    def list_courses(self) -> list[Course]:
        return list(self._courses)

    def get_course(self, course_id: str) -> Course | None:
        return next((c for c in self._courses if c.id == course_id), None)

    def list_sessions(
        self,
        course_code: str | None = None,
        session_date: date | None = None,
    ) -> list[AttendanceSession]:
        sessions = self._sessions
        if course_code and course_code != "all":
            sessions = [s for s in sessions if s.course_code == course_code]
        if session_date is not None:
            sessions = [s for s in sessions if s.session_date == session_date]
        return sorted(
            sessions,
            key=lambda s: (s.is_active, s.session_date, s.started_at),
            reverse=True,
        )

    def get_session(self, session_id: str) -> AttendanceSession | None:
        return next((s for s in self._sessions if s.id == session_id), None)

    def get_featured_session(self) -> AttendanceSession | None:
        active = next((s for s in self._sessions if s.is_active), None)
        if active is not None:
            return active
        ordered = self.list_sessions()
        return ordered[0] if ordered else None

    def start_session(self, course_id: str) -> AttendanceSession:
        course = self.get_course(course_id)
        if course is None:
            raise ValueError(f"Unknown course_id: {course_id}")

        today = date.today()
        now_time = datetime.now().strftime("%H:%M")
        # Keep at most one live session active at a time in the mock prototype
        for existing in self._sessions:
            if existing.is_active:
                existing.is_active = False
                existing.ended_at = now_time

        new_session = AttendanceSession(
            id=f"ses-{today.strftime('%Y%m%d')}-{course.code.lower().replace('-', '')}-{uuid4().hex[:4]}",
            course_id=course.id,
            course_code=course.code,
            course_name=course.name,
            session_date=today,
            started_at=now_time,
            ended_at=None,
            is_active=True,
            enrolled_count=0,
            present_count=0,
            late_count=0,
            excused_count=0,
            absent_count=0,
        )
        self._sessions.insert(0, new_session)

        # Pre-populate absent records for all enrolled students in this course
        initial_records: list[AttendanceRecord] = []
        for student in self._students:
            if course.code not in student.course_codes:
                continue
            initial_records.append(
                AttendanceRecord(
                    id=f"rec-{uuid4().hex[:8]}",
                    session_id=new_session.id,
                    student_id=student.id,
                    student_number=student.student_number,
                    student_name=student.full_name,
                    student_initials=student.initials,
                    course_code=course.code,
                    recorded_at=None,
                    status=AttendanceStatus.absent,
                    attendance_rate=student.attendance_rate,
                    confidence=None,
                )
            )
        self._records = initial_records + self._records
        self._recompute_metrics()
        return new_session

    def close_session(self, session_id: str) -> AttendanceSession | None:
        session = self.get_session(session_id)
        if session is None:
            return None
        if session.is_active:
            session.is_active = False
            session.ended_at = datetime.now().strftime("%H:%M")
        return session

    def list_records(
        self,
        session_id: str | None = None,
        course_code: str | None = None,
        status: AttendanceStatus | None = None,
        session_date: date | None = None,
    ) -> list[AttendanceRecord]:
        records = list(self._records)
        if session_id is not None:
            records = [r for r in records if r.session_id == session_id]
        if course_code and course_code != "all":
            records = [r for r in records if r.course_code == course_code]
        if status is not None:
            records = [r for r in records if r.status == status]
        if session_date is not None:
            matching_session_ids = {
                s.id for s in self._sessions if s.session_date == session_date
            }
            records = [r for r in records if r.session_id in matching_session_ids]
        return records

    def record_attendance(
        self,
        session_id: str,
        student_number: str,
        status: AttendanceStatus = AttendanceStatus.present,
        confidence: float | None = None,
        recorded_at: str | None = None,
    ) -> tuple[AttendanceRecord, bool]:
        session = self.get_session(session_id)
        if session is None:
            raise KeyError(f"Session not found: {session_id}")

        student = next(
            (s for s in self._students if s.student_number == student_number),
            None,
        )
        if student is None:
            raise KeyError(f"Student not found: {student_number}")

        timestamp = recorded_at or datetime.now().strftime("%H:%M")
        existing = next(
            (
                r
                for r in self._records
                if r.session_id == session_id and r.student_number == student_number
            ),
            None,
        )
        if existing is not None:
            # Allow transitioning an initially absent student to present/late/excused
            if existing.status != AttendanceStatus.absent or status == AttendanceStatus.absent:
                return existing, True

            existing.status = status
            existing.recorded_at = timestamp
            existing.confidence = confidence
            self._records.remove(existing)
            self._records.insert(0, existing)
            self._recompute_metrics()
            return existing, False

        new_record = AttendanceRecord(
            id=f"rec-{uuid4().hex[:8]}",
            session_id=session.id,
            student_id=student.id,
            student_number=student.student_number,
            student_name=student.full_name,
            student_initials=student.initials,
            course_code=session.course_code,
            recorded_at=None if status == AttendanceStatus.absent else timestamp,
            status=status,
            attendance_rate=student.attendance_rate,
            confidence=confidence,
        )
        self._records.insert(0, new_record)
        self._recompute_metrics()
        return new_record, False

    def list_students(self, query: str | None = None) -> list[Student]:
        if not query or not query.strip():
            return list(self._students)
        needle = query.strip().lower()
        return [
            s
            for s in self._students
            if needle in s.full_name.lower()
            or needle in s.student_number.lower()
            or needle in s.email.lower()
            or any(needle in code.lower() for code in s.course_codes)
        ]

    def create_student(
        self,
        student_number: str,
        full_name: str,
        email: str,
        course_code: str = "BLG-201",
        has_face_encoding: bool = False,
    ) -> Student:
        clean_number = student_number.strip()
        clean_name = full_name.strip()
        clean_email = email.strip()
        clean_course = course_code.strip()

        if (
            len(clean_number) < 2
            or len(clean_name) < 2
            or len(clean_email) < 5
            or "@" not in clean_email
            or not any(c.code == clean_course for c in self._courses)
        ):
            raise ValueError("invalid")

        existing = next(
            (s for s in self._students if s.student_number == clean_number),
            None,
        )
        if existing is not None:
            raise ValueError("duplicate")

        student = Student(
            id=f"stu-{uuid4().hex[:6]}",
            student_number=clean_number,
            full_name=clean_name,
            initials=_compute_initials(clean_name),
            email=clean_email,
            course_codes=[clean_course],
            attendance_rate=100,
            has_face_encoding=has_face_encoding,
        )
        self._students.insert(0, student)

        # Keep active sessions for the selected course aligned with the new roster count
        for session in self._sessions:
            if session.is_active and session.course_code == clean_course:
                self._records.append(
                    AttendanceRecord(
                        id=f"rec-{uuid4().hex[:8]}",
                        session_id=session.id,
                        student_id=student.id,
                        student_number=student.student_number,
                        student_name=student.full_name,
                        student_initials=student.initials,
                        course_code=clean_course,
                        recorded_at=None,
                        status=AttendanceStatus.absent,
                        attendance_rate=student.attendance_rate,
                        confidence=None,
                    )
                )

        self._recompute_metrics()
        return student

    def get_trend_series(self, range_key: str = "1m") -> TrendSeries:
        today = date.today()
        avg_rate = (
            round(
                sum(s.attendance_percentage for s in self._sessions)
                / len(self._sessions),
                1,
            )
            if self._sessions
            else 0.0
        )

        if range_key == "1h":
            points = [
                TrendPoint(
                    label=_WEEKDAY_SHORT_TR[(today - timedelta(days=4 - i)).weekday()],
                    rate=rate,
                )
                for i, rate in enumerate([78.0, 81.5, 80.0, 83.2, avg_rate])
            ]
            return TrendSeries(
                range_key="1h",
                headline_rate=avg_rate,
                delta_text="+1.8% geçen hafta",
                points=points,
            )

        if range_key == "term":
            offsets = [75, 60, 45, 30, 15, 0]
            rates = [74.5, 78.0, 80.4, 79.8, 82.1, avg_rate]
            return TrendSeries(
                range_key="term",
                headline_rate=round(avg_rate - 1.2, 1),
                delta_text="+3.9% dönem başından",
                points=[
                    TrendPoint(
                        label=_format_short_date_tr(today - timedelta(days=offset)),
                        rate=rate,
                    )
                    for offset, rate in zip(offsets, rates)
                ],
            )

        month_offsets = [14, 12, 10, 8, 6, 4, 2, 0]
        month_rates = [76.2, 79.4, 78.1, 81.8, 80.5, 83.0, 82.4, avg_rate]
        return TrendSeries(
            range_key="1m",
            headline_rate=avg_rate,
            delta_text="+2.4% geçen ay",
            points=[
                TrendPoint(
                    label=_format_short_date_tr(today - timedelta(days=offset)),
                    rate=rate,
                )
                for offset, rate in zip(month_offsets, month_rates)
            ],
        )

    def get_calendar_days(self, selected_date: date | None = None) -> list[CalendarDay]:
        today = date.today()
        active_dates = {s.session_date for s in self._sessions}

        if today.weekday() < 5:
            monday = today - timedelta(days=today.weekday())
            window = [monday + timedelta(days=offset) for offset in range(5)]
        else:
            window = [today - timedelta(days=4 - offset) for offset in range(5)]

        return [
            CalendarDay(
                iso_date=day_date.isoformat(),
                day_short=_WEEKDAY_SHORT_TR[day_date.weekday()],
                day_num=day_date.day,
                has_session=day_date in active_dates,
                is_selected=selected_date is not None and day_date == selected_date,
                is_today=day_date == today,
            )
            for day_date in window
        ]

    def export_session_csv(self, session_id: str) -> str | None:
        session = self.get_session(session_id)
        if session is None:
            return None

        records = self.list_records(session_id=session_id)
        buffer = io.StringIO()
        # UTF-8 BOM ensures Excel opens Turkish characters properly
        buffer.write("\ufeff")
        writer = csv.writer(buffer)
        writer.writerow(
            [
                "Oturum ID",
                "Ders Kodu",
                "Ders Adı",
                "Tarih",
                "Öğrenci No",
                "Öğrenci Adı",
                "Giriş Saati",
                "Durum",
                "Katılım Oranı (%)",
            ]
        )
        for record in records:
            writer.writerow(
                [
                    session.id,
                    session.course_code,
                    session.course_name,
                    session.session_date.isoformat(),
                    record.student_number,
                    record.student_name,
                    record.recorded_at or "-",
                    get_status_label_tr(record.status),
                    record.attendance_rate,
                ]
            )
        return buffer.getvalue()
