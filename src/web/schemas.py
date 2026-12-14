"""Pydantic schemas and domain models for the attendance web interface."""

from __future__ import annotations

from datetime import date
from enum import Enum

from pydantic import BaseModel, Field


class AttendanceStatus(str, Enum):
    """Attendance state of a student within a session."""

    present = "present"
    late = "late"
    excused = "excused"
    absent = "absent"


STATUS_LABELS_TR: dict[AttendanceStatus, str] = {
    AttendanceStatus.present: "Katıldı",
    AttendanceStatus.late: "Geç",
    AttendanceStatus.excused: "İzinli",
    AttendanceStatus.absent: "Yok",
}


def get_status_label_tr(status: AttendanceStatus) -> str:
    """Return the Turkish display label for an attendance status."""
    return STATUS_LABELS_TR[status]


class Course(BaseModel):
    """Academic course managed in the attendance system."""

    id: str
    code: str
    name: str
    semester: str
    enrolled_count: int
    instructor: str


class Student(BaseModel):
    """Registered student profile."""

    id: str
    student_number: str
    full_name: str
    initials: str
    email: str
    course_codes: list[str]
    attendance_rate: int
    has_face_encoding: bool


class AttendanceSession(BaseModel):
    """Single class attendance session."""

    id: str
    course_id: str
    course_code: str
    course_name: str
    session_date: date
    started_at: str
    ended_at: str | None = None
    is_active: bool
    enrolled_count: int
    present_count: int
    late_count: int
    excused_count: int
    absent_count: int

    @property
    def attended_count(self) -> int:
        """Total students who attended (on time + late)."""
        return self.present_count + self.late_count

    @property
    def non_attended_count(self) -> int:
        """Total students who did not attend (excused + absent)."""
        return self.excused_count + self.absent_count

    @property
    def attendance_percentage(self) -> float:
        """Attendance percentage for the session."""
        if self.enrolled_count <= 0:
            return 0.0
        return round((self.attended_count / self.enrolled_count) * 100.0, 1)


class AttendanceRecord(BaseModel):
    """Single student's attendance log entry in a session."""

    id: str
    session_id: str
    student_id: str
    student_number: str
    student_name: str
    student_initials: str
    course_code: str
    recorded_at: str | None = None
    status: AttendanceStatus
    attendance_rate: int
    confidence: float | None = None


class TrendPoint(BaseModel):
    """Single data point in the attendance trend chart."""

    label: str
    rate: float


class TrendSeries(BaseModel):
    """Trend chart dataset for a selected period."""

    range_key: str
    headline_rate: float
    delta_text: str
    points: list[TrendPoint]


class CalendarDay(BaseModel):
    """Day item in the mini weekly calendar strip."""

    iso_date: str
    day_short: str
    day_num: int
    has_session: bool
    is_selected: bool
    is_today: bool = False


class AttendanceCreateRequest(BaseModel):
    """JSON payload sent by the camera/recognition service to log attendance."""

    session_id: str
    student_number: str
    status: AttendanceStatus = AttendanceStatus.present
    confidence: float | None = Field(default=None, ge=0.0, le=1.0)
    recorded_at: str | None = None


class AttendanceCreateResponse(BaseModel):
    """Response returned after processing a recognition attendance event."""

    duplicate: bool
    record: AttendanceRecord


class SessionCreateRequest(BaseModel):
    """JSON payload to start a new attendance session."""

    course_id: str


class StudentCreateRequest(BaseModel):
    """JSON payload to register a new student."""

    student_number: str = Field(min_length=2, max_length=32)
    full_name: str = Field(min_length=2, max_length=120)
    email: str = Field(min_length=5, max_length=120)
    course_code: str = "BLG-201"
