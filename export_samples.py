# export_samples.py
"""Сохраняет по N документов с КАЖДОГО источника в data/samples/ (.html + .txt)."""
import sys, os, yaml, re
from urllib.parse import urlsplit
from pymongo import MongoClient

def safe_name(url: str) -> str:
    parts = urlsplit(url)
    slug = (parts.netloc + parts.path).strip("/").replace("/", "_")
    return re.sub(r"[^A-Za-z0-9_.-]", "_", slug)[:120]

def main():
    if len(sys.argv) < 2:
        print("Usage: python export_samples.py <config.yaml> [N_per_source]")
        sys.exit(1)
    cfg = yaml.safe_load(open(sys.argv[1], encoding="utf-8"))
    n_per_source = int(sys.argv[2]) if len(sys.argv) > 2 else 3
    db = MongoClient(cfg["db"]["uri"])[cfg["db"]["name"]]

    os.makedirs("data/samples", exist_ok=True)

    # 1) узнаём список источников, которые реально есть в базе
    sources = [s["_id"] for s in db.documents.aggregate([
        {"$group": {"_id": "$source"}}
    ])]
    print(f"Sources in DB: {sources}")

    total = 0
    for src in sorted(sources):
        docs = db.documents.find(
            {"source": src},
            {"url": 1, "raw_html": 1, "text": 1, "source": 1}
        ).limit(n_per_source)

        for i, d in enumerate(docs):
            base = f"data/samples/{src}_{i:02d}_{safe_name(d['url'])}"
            open(base + ".html", "w", encoding="utf-8").write(d["raw_html"])
            open(base + ".txt", "w", encoding="utf-8").write(d.get("text", ""))
            total += 1
            print(f"  [{src}] {d['url']}")

    print(f"Exported {total} samples ({n_per_source} per source) to data/samples/")

if __name__ == "__main__":
    main()