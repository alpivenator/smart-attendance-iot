"""FastAPI application factory for the attendance web panel."""

from __future__ import annotations

from pathlib import Path

from fastapi import FastAPI
from fastapi.staticfiles import StaticFiles
from fastapi.templating import Jinja2Templates

from src.web.repository import AttendanceRepository, MockAttendanceRepository
from src.web.routes import api, pages

WEB_DIR = Path(__file__).resolve().parent
TEMPLATES_DIR = WEB_DIR / "templates"
STATIC_DIR = WEB_DIR / "static"


def create_app(repository: AttendanceRepository | None = None) -> FastAPI:
    """Create and configure the FastAPI web application."""
    application = FastAPI(
        title="Yüz Tanımalı Ders Yoklama Paneli",
        description="Öğretim elemanı web paneli ve yoklama HTTP API iskeleti",
        version="0.1.0",
    )

    application.state.repository = repository or MockAttendanceRepository()
    application.state.templates = Jinja2Templates(directory=str(TEMPLATES_DIR))

    application.mount(
        "/static",
        StaticFiles(directory=str(STATIC_DIR)),
        name="static",
    )

    application.include_router(pages.router)
    application.include_router(api.router)

    return application


app = create_app()
