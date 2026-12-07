#!/usr/bin/env python3
import argparse
import subprocess
from flask import Flask, request, render_template_string

TEMPLATE = """
<!doctype html>
<html lang="ru">
<head>
  <meta charset="utf-8"/>
  <title>Булев поиск — ЛР4</title>
  <style>
    body { font-family: system-ui, sans-serif; max-width: 900px; margin: 2rem auto; padding: 0 1rem; }
    input[type=text] { width: 70%; padding: .5rem; }
    button { padding: .5rem 1rem; }
    .hit { margin: .75rem 0; padding: .75rem; border: 1px solid #ddd; border-radius: 8px; }
    .meta { color: #666; font-size: .9rem; }
    .err { color: #b00020; }
  </style>
</head>
<body>
  <h1>Булев поиск (ЛР4)</h1>
  <form method="get">
    <input type="text" name="q" value="{{ q }}" placeholder="например: binary AND search NOT tree"/>
    <button type="submit">Искать</button>
  </form>
  <p class="meta">Операторы: AND, OR, NOT, скобки. Несколько слов подряд = AND. Термы стеммятся (Porter).</p>
  {% if q %}
    <h2>Результатов: {{ n }}</h2>
    {% if error %}<p class="err">{{ error }}</p>{% endif %}
    {% for h in hits %}
      <div class="hit">
        <a href="{{ h.url }}" target="_blank" rel="noopener">{{ h.title or h.url }}</a>
        <div class="meta">doc_id={{ h.doc_id }}</div>
      </div>
    {% endfor %}
  {% endif %}
</body>
</html>
"""

app = Flask(__name__)
INDEX = None
SEARCH_BIN = None


def run_query(q: str):
    proc = subprocess.run(
        [SEARCH_BIN, INDEX],
        input=q + "\n",
        text=True,
        capture_output=True,
        timeout=60,
    )
    out = proc.stdout.splitlines()
    hits = []
    n = 0
    error = None
    for line in out:
        if line.startswith("HITS "):
            n = int(line.split()[1])
        elif line.startswith("ERROR"):
            error = line
        elif line.startswith("DOC "):
            # DOC id \t title \t url
            parts = line[4:].split("\t")
            if len(parts) >= 3:
                hits.append({"doc_id": parts[0].strip(), "title": parts[1], "url": parts[2]})
    return n, hits, error or (proc.stderr.strip() if proc.returncode else None)


@app.route("/", methods=["GET"])
def index():
    q = request.args.get("q", "").strip()
    n, hits, error = (0, [], None)
    if q:
        n, hits, error = run_query(q)
    return render_template_string(TEMPLATE, q=q, n=n, hits=hits, error=error)


def main():
    global INDEX, SEARCH_BIN
    ap = argparse.ArgumentParser()
    ap.add_argument("--index", required=True)
    ap.add_argument("--search-bin", required=True)
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--host", default="127.0.0.1")
    args = ap.parse_args()
    INDEX = args.index
    SEARCH_BIN = args.search_bin
    app.run(host=args.host, port=args.port, debug=False)


if __name__ == "__main__":
    main()