"""Server-rendered HTML page routes for the lecturer web panel."""

from __future__ import annotations

from datetime import date
from typing import Any

from fastapi import APIRouter, File, Form, Request, UploadFile, status
from fastapi.responses import HTMLResponse, RedirectResponse
from fastapi.templating import Jinja2Templates

from src.web.repository import AttendanceRepository
from src.web.schemas import AttendanceStatus, TrendPoint, get_status_label_tr

router = APIRouter(tags=["Web Pages"])


def _get_repository(request: Request) -> AttendanceRepository:
    return request.app.state.repository


def _get_templates(request: Request) -> Jinja2Templates:
    return request.app.state.templates


def _safe_redirect_target(next_url: str, fallback: str = "/") -> str:
    """Prevent open redirects by allowing only local relative paths."""
    if next_url.startswith("/") and not next_url.startswith("//"):
        return next_url
    return fallback


def _build_trend_svg(points: list[TrendPoint]) -> dict[str, Any]:
    """Compute smooth SVG curve, area fill, and marker coordinates for the trend card."""
    width = 460.0
    height = 112.0
    pad_x = 16.0
    pad_top = 14.0
    pad_bottom = 14.0
    usable_w = width - 2 * pad_x
    usable_h = height - pad_top - pad_bottom

    if not points:
        return {
            "width": int(width),
            "height": int(height),
            "line_path": "",
            "area_path": "",
            "coords": [],
        }

    rates = [p.rate for p in points]
    min_rate = min(rates) - 4.0
    max_rate = max(rates) + 3.0
    span = max(max_rate - min_rate, 1.0)

    coords: list[dict[str, Any]] = []
    step_x = usable_w / max(len(points) - 1, 1)
    for idx, point in enumerate(points):
        x = pad_x + idx * step_x
        y = pad_top + usable_h - ((point.rate - min_rate) / span) * usable_h
        coords.append(
            {
                "x": round(x, 1),
                "y": round(y, 1),
                "label": point.label,
                "rate": point.rate,
            }
        )

    if len(coords) == 1:
        x0, y0 = coords[0]["x"], coords[0]["y"]
        line_path = f"M {x0} {y0}"
        area_path = f"M {x0} {height} L {x0} {y0} L {x0} {height} Z"
    else:
        segments = [f"M {coords[0]['x']} {coords[0]['y']}"]
        for i in range(len(coords) - 1):
            p0 = coords[i]
            p1 = coords[i + 1]
            cx = round((p0["x"] + p1["x"]) / 2.0, 1)
            segments.append(
                f"C {cx} {p0['y']}, {cx} {p1['y']}, {p1['x']} {p1['y']}"
            )
        line_path = " ".join(segments)
        area_path = (
            f"{line_path} L {coords[-1]['x']} {height} "
            f"L {coords[0]['x']} {height} Z"
        )

    return {
        "width": int(width),
        "height": int(height),
        "line_path": line_path,
        "area_path": area_path,
        "coords": coords,
    }


def _parse_optional_date(raw_date: str | None) -> date | None:
    if not raw_date:
        return None
    try:
        return date.fromisoformat(raw_date)
    except ValueError:
        return None


def _parse_optional_status(raw_status: str) -> AttendanceStatus | None:
    if not raw_status or raw_status == "all":
        return None
    try:
        return AttendanceStatus(raw_status)
    except ValueError:
        return None


@router.get("/", response_class=HTMLResponse)
def overview_page(
    request: Request,
    range: str = "1m",
    course: str = "all",
    status_filter: str | None = None,
    day: str | None = None,
) -> HTMLResponse:
    """Render the lecturer overview dashboard."""
    repo = _get_repository(request)
    templates = _get_templates(request)

    raw_status = status_filter or request.query_params.get("status", "all")
    parsed_status = _parse_optional_status(raw_status)
    selected_date = _parse_optional_date(day)

    featured_session = repo.get_featured_session()
    courses = repo.list_courses()
    trend = repo.get_trend_series(range_key=range)
    trend_svg = _build_trend_svg(trend.points)
    calendar_days = repo.get_calendar_days(selected_date=selected_date)

    records = repo.list_records(
        course_code=course,
        status=parsed_status,
        session_date=selected_date,
    )
    if parsed_status is None:
        # Highlight recent check-ins first while keeping absent entries available under filters
        records = sorted(records, key=lambda r: r.recorded_at is None)
    records = records[:6]

    context = {
        "active_nav": "overview",
        "page_title": "Genel Bakış",
        "page_subtitle": "Aktif yoklama oturumu, katılım trendi ve son kayıtlar",
        "courses": courses,
        "featured_session": featured_session,
        "trend": trend,
        "trend_svg": trend_svg,
        "selected_range": trend.range_key,
        "selected_course": course,
        "selected_status": raw_status if parsed_status else "all",
        "selected_day": selected_date.isoformat() if selected_date else "",
        "calendar_days": calendar_days,
        "records": records,
        "status_label": get_status_label_tr,
    }
    return templates.TemplateResponse(
        request=request,
        name="overview.html",
        context=context,
    )


@router.get("/attendance", response_class=HTMLResponse)
def attendance_history_page(
    request: Request,
    course: str = "all",
    day: str | None = None,
    session_id: str | None = None,
) -> HTMLResponse:
    """Render past and active attendance sessions with detail table."""
    repo = _get_repository(request)
    templates = _get_templates(request)

    parsed_date = _parse_optional_date(day)
    courses = repo.list_courses()
    sessions = repo.list_sessions(course_code=course, session_date=parsed_date)

    selected_session = None
    if session_id:
        selected_session = repo.get_session(session_id)
    if selected_session is None and sessions:
        selected_session = sessions[0]

    session_records = (
        repo.list_records(session_id=selected_session.id)
        if selected_session
        else []
    )

    context = {
        "active_nav": "attendance",
        "page_title": "Geçmiş Yoklamalar",
        "page_subtitle": "Oturum bazlı katılım kayıtları ve CSV dışa aktarma",
        "courses": courses,
        "sessions": sessions,
        "selected_session": selected_session,
        "session_records": session_records,
        "selected_course": course,
        "selected_day": parsed_date.isoformat() if parsed_date else "",
        "status_label": get_status_label_tr,
    }
    return templates.TemplateResponse(
        request=request,
        name="attendance.html",
        context=context,
    )


@router.get("/students", response_class=HTMLResponse)
def students_page(
    request: Request,
    q: str = "",
    created: str | None = None,
    error: str | None = None,
) -> HTMLResponse:
    """Render registered students list and registration modal."""
    repo = _get_repository(request)
    templates = _get_templates(request)

    students = repo.list_students(query=q)
    courses = repo.list_courses()

    context = {
        "active_nav": "students",
        "page_title": "Öğrenciler",
        "page_subtitle": "Kayıtlı öğrenciler, yüz verisi durumu ve devam oranları",
        "students": students,
        "courses": courses,
        "query": q,
        "created_flag": created == "1",
        "error_message": error,
    }
    return templates.TemplateResponse(
        request=request,
        name="students.html",
        context=context,
    )


@router.post("/students")
async def register_student_form(
    request: Request,
    student_number: str = Form(...),
    full_name: str = Form(...),
    email: str = Form(...),
    course_code: str = Form("BLG-201"),
    photo: UploadFile | None = File(default=None),
) -> RedirectResponse:
    """Handle student creation form submission from the students modal."""
    repo = _get_repository(request)
    has_face_encoding = bool(photo and photo.filename)
    try:
        repo.create_student(
            student_number=student_number,
            full_name=full_name,
            email=email,
            course_code=course_code,
            has_face_encoding=has_face_encoding,
        )
    except ValueError as exc:
        error_code = "duplicate" if "duplicate" in str(exc) else "invalid"
        return RedirectResponse(
            url=f"/students?error={error_code}",
            status_code=status.HTTP_303_SEE_OTHER,
        )

    return RedirectResponse(
        url="/students?created=1",
        status_code=status.HTTP_303_SEE_OTHER,
    )


@router.get("/courses", response_class=HTMLResponse)
def courses_page(request: Request) -> HTMLResponse:
    """Render courses overview and session management actions."""
    repo = _get_repository(request)
    templates = _get_templates(request)

    courses = repo.list_courses()
    all_sessions = repo.list_sessions()
    active_by_course = {
        s.course_id: s for s in all_sessions if s.is_active
    }
    latest_by_course: dict[str, Any] = {}
    for session in all_sessions:
        latest_by_course.setdefault(session.course_id, session)

    context = {
        "active_nav": "courses",
        "page_title": "Dersler ve Oturumlar",
        "page_subtitle": "Ders bazlı yoklama oturumu başlatma ve durum takibi",
        "courses": courses,
        "active_by_course": active_by_course,
        "latest_by_course": latest_by_course,
        "recent_sessions": all_sessions[:6],
    }
    return templates.TemplateResponse(
        request=request,
        name="courses.html",
        context=context,
    )


@router.post("/sessions/start")
def start_session_form(
    request: Request,
    course_id: str = Form(...),
    next_url: str = Form("/"),
) -> RedirectResponse:
    """Start a new attendance session from an HTML form and redirect back."""
    repo = _get_repository(request)
    repo.start_session(course_id)
    return RedirectResponse(
        url=_safe_redirect_target(next_url),
        status_code=status.HTTP_303_SEE_OTHER,
    )


@router.post("/sessions/{session_id}/close")
def close_session_form(
    request: Request,
    session_id: str,
    next_url: str = Form("/"),
) -> RedirectResponse:
    """Close an active attendance session from an HTML form and redirect back."""
    repo = _get_repository(request)
    repo.close_session(session_id)
    return RedirectResponse(
        url=_safe_redirect_target(next_url),
        status_code=status.HTTP_303_SEE_OTHER,
    )
