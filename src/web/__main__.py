"""CLI entry point to run the web panel locally via `python -m src.web`."""

from __future__ import annotations

import os

import uvicorn


def main() -> None:
    """Start the uvicorn HTTP server for local development."""
    host = os.getenv("HOST", "127.0.0.1")
    port = int(os.getenv("PORT", "8000"))
    reload_enabled = os.getenv("WEB_RELOAD", "0") == "1"
    uvicorn.run(
        "src.web.app:app",
        host=host,
        port=port,
        reload=reload_enabled,
    )


if __name__ == "__main__":
    main()
