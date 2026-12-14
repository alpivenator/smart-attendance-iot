"""Tests for the FastAPI + Jinja2 web interface skeleton."""

from __future__ import annotations

import csv
import io
import sys
from datetime import date
from pathlib import Path

import pytest
from fastapi.testclient import TestClient

ROOT_DIR = Path(__file__).resolve().parent.parent
if str(ROOT_DIR) not in sys.path:
    sys.path.insert(0, str(ROOT_DIR))

from src.web.app import create_app  # noqa: E402
from src.web.repository import MockAttendanceRepository  # noqa: E402


@pytest.fixture()
def repo() -> MockAttendanceRepository:
    """Create a fresh isolated mock repository per test."""
    return MockAttendanceRepository()


@pytest.fixture()
def client(repo: MockAttendanceRepository) -> TestClient:
    """Create an isolated TestClient backed by the fresh mock repository."""
    app = create_app(repository=repo)
    return TestClient(app)


def test_html_pages_render_ok(client: TestClient) -> None:
    expected_titles = {
        "/": "Genel Bakış",
        "/attendance": "Geçmiş Yoklamalar",
        "/students": "Öğrenciler",
        "/courses": "Dersler ve Oturumlar",
    }
    for path, title in expected_titles.items():
        response = client.get(path)
        assert response.status_code == 200
        assert title in response.text


def test_overview_filters_and_range(
    client: TestClient, repo: MockAttendanceRepository
) -> None:
    trend_1h = repo.get_trend_series("1h")
    range_response = client.get("/?range=1h")
    assert range_response.status_code == 200
    assert f"{trend_1h.headline_rate}%" in range_response.text

    filtered_response = client.get("/?course=BLG-201&status=present")
    assert filtered_response.status_code == 200
    assert "Ali Yılmaz" in filtered_response.text
    assert "Can Kaya" not in filtered_response.text
    assert "Burak Çelik" not in filtered_response.text


def test_session_close_and_start_flow(client: TestClient) -> None:
    initial_page = client.get("/")
    assert "Oturumu Bitir" in initial_page.text

    close_resp = client.post(
        "/sessions/ses-blg201-live/close",
        data={"next_url": "/"},
        follow_redirects=False,
    )
    assert close_resp.status_code == 303
    assert close_resp.headers["location"] == "/"

    closed_page = client.get("/")
    assert "Yeni Oturum Başlat" in closed_page.text
    assert 'name="course_id"' in closed_page.text

    start_resp = client.post(
        "/sessions/start",
        data={"course_id": "crs-blg302", "next_url": "/"},
        follow_redirects=False,
    )
    assert start_resp.status_code == 303

    reopened_page = client.get("/")
    assert "Oturumu Bitir" in reopened_page.text
    assert "BLG-302 · Canlı oturum açık" in reopened_page.text


def test_single_source_of_truth_counts_and_csv(
    client: TestClient, repo: MockAttendanceRepository
) -> None:
    courses_by_code = {c.code: c for c in repo.list_courses()}
    sessions_resp = client.get("/api/v1/sessions")
    assert sessions_resp.status_code == 200
    sessions = sessions_resp.json()
    assert len(sessions) == 6

    for ses in sessions:
        attended = ses["present_count"] + ses["late_count"]
        non_attended = ses["excused_count"] + ses["absent_count"]
        assert ses["enrolled_count"] == attended + non_attended
        assert ses["enrolled_count"] == courses_by_code[ses["course_code"]].enrolled_count

        session_records = repo.list_records(session_id=ses["id"])
        assert len(session_records) == ses["enrolled_count"]

        csv_resp = client.get(f"/api/v1/sessions/{ses['id']}/export.csv")
        assert csv_resp.status_code == 200
        csv_text = csv_resp.content.decode("utf-8-sig")
        rows = list(csv.reader(io.StringIO(csv_text)))
        # Header + 1 row per enrolled student
        assert len(rows) - 1 == ses["enrolled_count"]


def test_attendance_history_hides_confidence_column(client: TestClient) -> None:
    resp = client.get("/attendance")
    assert resp.status_code == 200
    assert "<th>Güven</th>" not in resp.text
    assert "<th>Dönem Devamı</th>" in resp.text


def test_register_student_updates_course_and_active_session(
    client: TestClient, repo: MockAttendanceRepository
) -> None:
    before_course = repo.get_course("crs-blg201")
    before_session = repo.get_session("ses-blg201-live")
    assert before_course is not None
    assert before_session is not None
    before_enrolled = before_course.enrolled_count

    resp = client.post(
        "/students",
        data={
            "student_number": "230101099",
            "full_name": "Ayşe Yıldız",
            "email": "ayse.yildiz@ogr.edu.tr",
            "course_code": "BLG-201",
        },
        follow_redirects=False,
    )
    assert resp.status_code == 303
    assert resp.headers["location"] == "/students?created=1"

    students_page = client.get("/students")
    assert students_page.status_code == 200
    assert "Ayşe Yıldız" in students_page.text
    assert "230101099" in students_page.text

    after_course = repo.get_course("crs-blg201")
    after_session = repo.get_session("ses-blg201-live")
    assert after_course is not None
    assert after_session is not None
    assert after_course.enrolled_count == before_enrolled + 1
    assert after_session.enrolled_count == before_enrolled + 1
    assert len(repo.list_records(session_id="ses-blg201-live")) == before_enrolled + 1


def test_api_health(client: TestClient) -> None:
    resp = client.get("/api/v1/health")
    assert resp.status_code == 200
    assert resp.json() == {"status": "ok", "repository": "mock"}


def test_api_attendance_transitions_absent_and_prevents_duplicates(
    client: TestClient, repo: MockAttendanceRepository
) -> None:
    before_session = repo.get_session("ses-blg201-live")
    assert before_session is not None
    before_attended = before_session.attended_count

    # Student 230101008 (Selin Koç) starts absent in ses-blg201-live
    payload = {
        "session_id": "ses-blg201-live",
        "student_number": "230101008",
        "status": "present",
        "confidence": 0.95,
    }
    first = client.post("/api/v1/attendance", json=payload)
    assert first.status_code == 201
    first_body = first.json()
    assert first_body["duplicate"] is False
    assert first_body["record"]["student_name"] == "Selin Koç"
    assert first_body["record"]["status"] == "present"

    after_session = repo.get_session("ses-blg201-live")
    assert after_session is not None
    assert after_session.attended_count == before_attended + 1

    second = client.post("/api/v1/attendance", json=payload)
    assert second.status_code == 200
    second_body = second.json()
    assert second_body["duplicate"] is True
    assert second_body["record"]["id"] == first_body["record"]["id"]


def test_calendar_selection_and_navigation_cleanup(client: TestClient) -> None:
    default_page = client.get("/")
    assert default_page.status_code == 200
    assert "calendar-day is-today " in default_page.text
    assert "is-selected" not in default_page.text
    assert "/api/v1/health" not in default_page.text
    assert "notif-dot" not in default_page.text
    assert 'href="/docs"' in default_page.text

    today_iso = date.today().isoformat()
    selected_page = client.get(f"/?day={today_iso}")
    assert selected_page.status_code == 200
    assert "is-selected" in selected_page.text


def test_api_export_session_csv(client: TestClient) -> None:
    resp = client.get("/api/v1/sessions/ses-blg201-live/export.csv")
    assert resp.status_code == 200
    assert "text/csv" in resp.headers["content-type"]
    assert "Ali Yılmaz" in resp.text
    assert "BLG-201" in resp.text
