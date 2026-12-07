import os
import socket
import threading
import time
import pytest
import yaml
from http.server import BaseHTTPRequestHandler, HTTPServer
from pymongo import MongoClient

# ---------- фейковый сайт ----------

class FakeSite:
    """Держит в памяти HTML страниц и robots.txt; отдаёт по HTTP."""
    def __init__(self):
        self.pages = {}
        self.robots = "User-agent: *\nAllow: /\n"
        self.server = None
        self.thread = None

    def add(self, path, html):
        self.pages[path] = html

    def _make_handler(self):
        site = self

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self):
                if self.path == "/robots.txt":
                    body = site.robots.encode()
                    self.send_response(200)
                    self.send_header("Content-Type", "text/plain")
                    self.send_header("Content-Length", str(len(body)))
                    self.end_headers()
                    self.wfile.write(body)
                    return
                html = site.pages.get(self.path)
                if html is None:
                    self.send_response(404)
                    self.end_headers()
                    return
                body = html.encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, *args):
                pass  # не засорять вывод pytest

        return Handler

    def start(self):
        self.server = HTTPServer(("127.0.0.1", 0), self._make_handler())
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        return f"http://127.0.0.1:{self.server.server_port}"

    def stop(self):
        if self.server:
            self.server.shutdown()
            self.server.server_close()


@pytest.fixture
def fake_site():
    site = FakeSite()
    base = site.start()
    yield site, base
    site.stop()


# ---------- тестовая Mongo ----------

@pytest.fixture
def test_db():
    client = MongoClient("mongodb://localhost:27017")
    db = client["cs_corpus_test"]
    # чистим перед тестом
    for c in ("documents", "frontier", "sources_state"):
        db[c].delete_many({})
    yield db
    # чистим после
    for c in ("documents", "frontier", "sources_state"):
        db[c].delete_many({})


# ---------- тестовый конфиг ----------

@pytest.fixture
def make_config(tmp_path, fake_site):
    """Возвращает функцию: make_config(sources, delay=0.01) -> путь к yaml."""
    site, base = fake_site

    def _make(sources, delay=0.01):
        cfg = {
            "db": {"uri": "mongodb://localhost:27017", "name": "cs_corpus_test"},
            "logic": {
                "delay": delay,
                "user_agent": "TestBot/1.0 (test@example.com)",
                "request_timeout": 5,
                "max_retries": 1,
                "idle_sleep_seconds": 1,
                "recrawl": {"enabled": False},
            },
            "sources": sources,
        }
        path = tmp_path / "config.yaml"
        path.write_text(yaml.safe_dump(cfg), encoding="utf-8")
        return str(path)

    return _make