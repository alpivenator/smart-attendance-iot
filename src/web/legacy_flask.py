"""Flask API and local attendance dashboard."""

from __future__ import annotations

import hmac
import os
import sqlite3
from datetime import datetime, timezone
from pathlib import Path
from uuid import UUID

from flask import Flask, abort, jsonify, redirect, render_template, request, session, url_for
from werkzeug.security import check_password_hash

from src.db import Store


def now() -> str:
    return datetime.now(timezone.utc).isoformat()


def validate_event(data: object) -> dict:
    if not isinstance(data, dict):
        raise ValueError("JSON object required")
    fields = ("event_id", "device_id", "event_type", "timestamp", "track_id",
              "total_entered", "total_exited", "occupancy")
    if any(field not in data for field in fields):
        raise ValueError("Missing event field")
    try:
        UUID(data["event_id"])
        parsed_time = datetime.fromisoformat(data["timestamp"])
    except (ValueError, TypeError, AttributeError) as error:
        raise ValueError("Invalid event ID or timestamp") from error
    if parsed_time.tzinfo is None or parsed_time.utcoffset() is None:
        raise ValueError("Timestamp must include a timezone")
    if not isinstance(data["device_id"], str) or not 1 <= len(data["device_id"]) <= 80:
        raise ValueError("Invalid device ID")
    if data["event_type"] not in ("enter", "exit"):
        raise ValueError("Invalid event type")
    if any(type(data[field]) is not int or data[field] < 0
           for field in ("track_id", "total_entered", "total_exited", "occupancy")):
        raise ValueError("Counters and track ID must be nonnegative integers")
    if type(data.get("simulated", False)) is not bool:
        raise ValueError("simulated must be a boolean")
    return {field: data[field] for field in fields} | {"simulated": data.get("simulated", False)}


def create_app(database: str | Path | None = None, *, device_token: str | None = None,
               admin_password_hash: str | None = None, secret_key: str | None = None) -> Flask:
    device_token = device_token or os.environ.get("SMART_ATTENDANCE_DEVICE_TOKEN")
    admin_password_hash = admin_password_hash or os.environ.get("SMART_ATTENDANCE_ADMIN_PASSWORD_HASH")
    secret_key = secret_key or os.environ.get("SMART_ATTENDANCE_SECRET_KEY")
    if not all((device_token, admin_password_hash, secret_key)):
        raise RuntimeError("Device token, admin password hash, and session secret are required")
    app = Flask(__name__)
    app.secret_key = secret_key
    app.config.update(SESSION_COOKIE_HTTPONLY=True, SESSION_COOKIE_SAMESITE="Lax",
                      SESSION_COOKIE_SECURE=os.environ.get("SMART_ATTENDANCE_HTTPS") == "1")
    store = Store(database or os.environ.get("SMART_ATTENDANCE_DB", "data/attendance.sqlite3"))

    def require_device() -> None:
        supplied = request.headers.get("Authorization", "")
        if not hmac.compare_digest(supplied, f"Bearer {device_token}"):
            abort(401)

    def require_admin() -> None:
        if not session.get("admin"):
            abort(401)

    def require_form() -> None:
        require_admin()
        supplied = request.form.get("csrf_token", "")
        if not hmac.compare_digest(supplied, session.get("csrf_token", "")):
            abort(403)

    @app.post("/api/events")
    def add_event():
        require_device()
        try:
            event = validate_event(request.get_json(silent=True))
        except ValueError as error:
            return jsonify(error=str(error)), 400
        existing = store.get_event(event["event_id"])
        if existing:
            if any(existing[key] != event[key] for key in event if key != "simulated") \
                    or bool(existing["simulated"]) != event["simulated"]:
                return jsonify(error="Event ID already used with different data"), 409
            return jsonify(status="duplicate"), 200
        created = store.add_event(event, event["simulated"])
        if not created:
            existing = store.get_event(event["event_id"])
            if any(existing[key] != event[key] for key in event if key != "simulated") \
                    or bool(existing["simulated"]) != event["simulated"]:
                return jsonify(error="Event ID already used with different data"), 409
        return jsonify(status="created" if created else "duplicate"), 201 if created else 200

    @app.post("/api/heartbeat")
    def heartbeat():
        require_device()
        data = request.get_json(silent=True)
        if not isinstance(data, dict) or not isinstance(data.get("device_id"), str) \
                or not 1 <= len(data["device_id"]) <= 80 \
                or type(data.get("simulated", False)) is not bool:
            return jsonify(error="Invalid heartbeat"), 400
        store.heartbeat(data["device_id"], now(), data.get("simulated", False))
        return jsonify(status="ok")

    @app.get("/api/occupancy")
    def occupancy():
        require_device()
        return jsonify(store.dashboard()["latest"])

    @app.get("/api/attendance")
    def attendance_api():
        require_admin()
        return jsonify(store.dashboard()["attendance"])

    @app.route("/login", methods=["GET", "POST"])
    def login():
        error = None
        if request.method == "POST":
            if check_password_hash(admin_password_hash, request.form.get("password", "")):
                import secrets
                session.clear()
                session["admin"] = True
                session["csrf_token"] = secrets.token_urlsafe(32)
                return redirect(url_for("dashboard"))
            error = "Parola hatalı"
        return render_template("login.html", error=error)

    @app.get("/")
    def dashboard():
        if not session.get("admin"):
            return redirect(url_for("login"))
        data = store.dashboard()
        for device in data["devices"]:
            last_seen = datetime.fromisoformat(device["last_seen_at"])
            device["online"] = (datetime.now(timezone.utc) - last_seen).total_seconds() < 60
        return render_template("dashboard.html", data=data, csrf=session["csrf_token"])

    @app.post("/students")
    def students():
        require_form()
        try:
            student_no = request.form["student_no"].strip()
            name = request.form["name"].strip()
            if not student_no or not name:
                abort(400)
            store.add_student(student_no, name)
        except (KeyError, sqlite3.IntegrityError):
            abort(400)
        return redirect(url_for("dashboard"))

    @app.post("/students/<int:student_id>/edit")
    def edit_student(student_id: int):
        require_form()
        try:
            student_no = request.form["student_no"].strip()
            name = request.form["name"].strip()
            if not student_no or not name or not store.update_student(student_id, student_no, name):
                abort(400)
        except (KeyError, sqlite3.IntegrityError):
            abort(400)
        return redirect(url_for("dashboard"))

    @app.post("/students/<int:student_id>/delete")
    def delete_student(student_id: int):
        require_form()
        try:
            if not store.delete_student(student_id):
                abort(404)
        except sqlite3.IntegrityError:
            return "Yoklama kaydı olan öğrenci silinemez", 409
        return redirect(url_for("dashboard"))

    @app.post("/courses")
    def courses():
        require_form()
        try:
            store.add_course(request.form["code"].strip(), request.form["name"].strip())
        except (KeyError, sqlite3.IntegrityError):
            abort(400)
        return redirect(url_for("dashboard"))

    @app.post("/sessions")
    def sessions():
        require_form()
        try:
            store.start_session(int(request.form["course_id"]), now())
        except (KeyError, ValueError, sqlite3.IntegrityError):
            abort(400)
        return redirect(url_for("dashboard"))

    @app.post("/sessions/<int:session_id>/end")
    def end_session(session_id: int):
        require_form()
        if not store.end_session(session_id, now()):
            abort(404)
        return redirect(url_for("dashboard"))

    @app.post("/attendance")
    def record_attendance():
        require_form()
        try:
            created = store.record_attendance(int(request.form["session_id"]),
                                              int(request.form["student_id"]), now(), "manual")
        except (KeyError, ValueError, sqlite3.IntegrityError):
            abort(400)
        if not created:
            return redirect(url_for("dashboard"))
        return redirect(url_for("dashboard"))

    return app


if __name__ == "__main__":
    create_app().run(host="127.0.0.1", port=8000, debug=False)
