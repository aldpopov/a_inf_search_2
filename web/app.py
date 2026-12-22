#!/usr/bin/env python3
import argparse
import json
import subprocess
import time
from pathlib import Path
from urllib.parse import urlencode

from flask import Flask, render_template, request, redirect, url_for

app = Flask(__name__)
INDEX = None
SEARCH_BIN = None
PAGE_SIZE = 50
TIMINGS = None


def run_search(q: str, offset: int, limit: int):
    cmd = [
        SEARCH_BIN, INDEX,
        "--query", q,
        "--offset", str(offset),
        "--limit", str(limit),
    ]
    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    total = 0
    time_ms = None
    error = None
    hits = []
    for line in proc.stdout.splitlines():
        if line.startswith("TIME_MS "):
            try:
                time_ms = float(line.split(" ", 1)[1])
            except ValueError:
                pass
        elif line.startswith("HITS "):
            try:
                total = int(line.split(" ", 1)[1])
            except ValueError:
                total = 0
        elif line.startswith("ERROR "):
            error = line[6:].strip()
        elif line.startswith("DOC "):
            parts = line[4:].split("\t")
            # Новый формат: id \t score \t title \t url
            # Старый (без TF-IDF): id \t title \t url  — на всякий случай оставляем совместимость
            if len(parts) >= 4:
                try:
                    score = float(parts[1])
                except ValueError:
                    score = 0.0
                hits.append({
                    "doc_id": parts[0].strip(),
                    "score": score,
                    "title": parts[2],
                    "url": parts[3],
                })
            elif len(parts) >= 3:
                hits.append({
                    "doc_id": parts[0].strip(),
                    "score": None,
                    "title": parts[1],
                    "url": parts[2],
                })
    if proc.returncode != 0 and not error:
        error = (proc.stderr or "search failed").strip()
    return total, hits, time_ms, error


def log_timing(q, total, time_ms, page):
    if TIMINGS is None:
        return
    rec = {
        "ts": int(time.time()),
        "q": q,
        "total": total,
        "time_ms": time_ms,
        "page": page,
    }
    with open(TIMINGS, "a", encoding="utf-8") as f:
        f.write(json.dumps(rec, ensure_ascii=False) + "\n")


@app.route("/")
def home():
    return render_template("home.html")


@app.route("/search")
def search():
    q = (request.args.get("q") or "").strip()
    if not q:
        return redirect(url_for("home"))
    try:
        page = max(1, int(request.args.get("page", "1")))
    except ValueError:
        page = 1
    offset = (page - 1) * PAGE_SIZE
    total, hits, time_ms, error = run_search(q, offset, PAGE_SIZE)
    log_timing(q, total, time_ms, page)

    shown_from = 0 if total == 0 else offset + 1
    shown_to = min(offset + len(hits), total)
    has_next = offset + PAGE_SIZE < total
    has_prev = page > 1
    next_url = url_for("search") + "?" + urlencode({"q": q, "page": page + 1})
    prev_url = url_for("search") + "?" + urlencode({"q": q, "page": page - 1})

    return render_template(
        "results.html",
        q=q,
        page=page,
        total=total,
        hits=hits,
        time_ms=time_ms,
        error=error,
        shown_from=shown_from,
        shown_to=shown_to,
        has_next=has_next,
        has_prev=has_prev,
        next_url=next_url,
        prev_url=prev_url,
    )


def main():
    global INDEX, SEARCH_BIN, TIMINGS
    ap = argparse.ArgumentParser()
    ap.add_argument("--index", required=True)
    ap.add_argument("--search-bin", required=True)
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--timings", default=None,
                    help="jsonl для отчёта (по умолчанию ../results/timings.jsonl)")
    args = ap.parse_args()
    INDEX = args.index
    SEARCH_BIN = args.search_bin
    root = Path(__file__).resolve().parent.parent
    TIMINGS = args.timings or str(root / "results" / "timings.jsonl")
    Path(TIMINGS).parent.mkdir(parents=True, exist_ok=True)
    app.run(host=args.host, port=args.port, debug=False)


if __name__ == "__main__":
    main()