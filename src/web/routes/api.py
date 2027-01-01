"""JSON API routes under /api/v1 for camera/recognition integration and exports."""

from __future__ import annotations

from datetime import date

from fastapi import APIRouter, HTTPException, Request, Response, status
from fastapi.responses import JSONResponse

from src.web.repository import AttendanceRepository
from src.web.schemas import (
    AttendanceCreateRequest,
    AttendanceCreateResponse,
    AttendanceSession,
    SessionCreateRequest,
    Student,
    StudentCreateRequest,
)

router = APIRouter(prefix="/api/v1", tags=["Attendance API"])


def _get_repository(request: Request) -> AttendanceRepository:
    return request.app.state.repository


@router.get("/health")
def health_check() -> dict[str, str]:
    """Return service health status."""
    return {"status": "ok", "repository": "mock"}


@router.get("/sessions", response_model=list[AttendanceSession])
def list_sessions(
    request: Request,
    course_code: str | None = None,
    session_date: date | None = None,
) -> list[AttendanceSession]:
    """List attendance sessions with optional course and date filters."""
    repo = _get_repository(request)
    return repo.list_sessions(course_code=course_code, session_date=session_date)


@router.post(
    "/sessions",
    response_model=AttendanceSession,
    status_code=status.HTTP_201_CREATED,
)
def start_session(request: Request, payload: SessionCreateRequest) -> AttendanceSession:
    """Start a new attendance session for a course."""
    repo = _get_repository(request)
    try:
        return repo.start_session(payload.course_id)
    except ValueError as exc:
        raise HTTPException(
            status_code=status.HTTP_404_NOT_FOUND,
            detail=str(exc),
        ) from exc


@router.post("/sessions/{session_id}/close", response_model=AttendanceSession)
def close_session(request: Request, session_id: str) -> AttendanceSession:
    """Close an active attendance session."""
    repo = _get_repository(request)
    session = repo.close_session(session_id)
    if session is None:
        raise HTTPException(
            status_code=status.HTTP_404_NOT_FOUND,
            detail=f"Session not found: {session_id}",
        )
    return session


@router.post("/attendance", response_model=AttendanceCreateResponse)
def log_attendance(
    request: Request,
    payload: AttendanceCreateRequest,
) -> JSONResponse:
    """Record a student attendance event while preventing duplicate logs per session."""
    repo = _get_repository(request)
    try:
        record, duplicate = repo.record_attendance(
            session_id=payload.session_id,
            student_number=payload.student_number,
            status=payload.status,
            confidence=payload.confidence,
            recorded_at=payload.recorded_at,
        )
    except KeyError as exc:
        raise HTTPException(
            status_code=status.HTTP_404_NOT_FOUND,
            detail=str(exc),
        ) from exc

    body = AttendanceCreateResponse(duplicate=duplicate, record=record)
    http_status = status.HTTP_200_OK if duplicate else status.HTTP_201_CREATED
    return JSONResponse(content=body.model_dump(mode="json"), status_code=http_status)


@router.get("/sessions/{session_id}/export.csv")
def export_session_csv(request: Request, session_id: str) -> Response:
    """Export attendance records of a session as a downloadable CSV file."""
    repo = _get_repository(request)
    csv_text = repo.export_session_csv(session_id)
    if csv_text is None:
        raise HTTPException(
            status_code=status.HTTP_404_NOT_FOUND,
            detail=f"Session not found: {session_id}",
        )
    headers = {
        "Content-Disposition": f'attachment; filename="yoklama-{session_id}.csv"',
    }
    return Response(
        content=csv_text,
        media_type="text/csv; charset=utf-8",
        headers=headers,
    )


@router.get("/students", response_model=list[Student])
def list_students(request: Request, q: str | None = None) -> list[Student]:
    """List registered students with optional search query."""
    repo = _get_repository(request)
    return repo.list_students(query=q)


@router.post(
    "/students",
    response_model=Student,
    status_code=status.HTTP_201_CREATED,
)
def create_student(request: Request, payload: StudentCreateRequest) -> Student:
    """Register a new student in the system."""
    repo = _get_repository(request)
    try:
        return repo.create_student(
            student_number=payload.student_number,
            full_name=payload.full_name,
            email=payload.email,
            course_code=payload.course_code,
        )
    except ValueError as exc:
        raise HTTPException(
            status_code=status.HTTP_409_CONFLICT,
            detail=str(exc),
        ) from exc
