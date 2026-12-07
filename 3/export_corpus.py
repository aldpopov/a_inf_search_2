#!/usr/bin/env python3
"""Экспорт корпуса из MongoDB для токенизации (ЛР3)."""
import argparse
import json
import os
import sys
from pathlib import Path

import yaml
from pymongo import MongoClient
from tqdm import tqdm


def load_config(path: str):
    with open(path, "r", encoding="utf-8") as f:
        return yaml.safe_load(f)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("config", help="путь к config.yaml")
    ap.add_argument("--out", default="corpus", help="каталог вывода")
    args = ap.parse_args()

    cfg = load_config(args.config)
    client = MongoClient(cfg["db"]["uri"])
    db = client[cfg["db"]["name"]]

    out = Path(args.out)
    docs_dir = out / "docs"
    docs_dir.mkdir(parents=True, exist_ok=True)

    texts_path = out / "texts.txt"
    meta_path = out / "meta.jsonl"

    cursor = db.documents.find(
        {},
        {"url": 1, "source": 1, "title": 1, "text": 1, "word_count": 1, "char_count": 1},
    )
    total = db.documents.count_documents({})

    n = 0
    total_chars = 0
    with texts_path.open("w", encoding="utf-8") as ftxt, \
         meta_path.open("w", encoding="utf-8") as fmeta:
        for doc in tqdm(cursor, total=total, desc="export"):
            text = (doc.get("text") or "").strip()
            if not text:
                continue
            title = (doc.get("title") or "").strip()
            # title + body; документ отделяется пустой строкой-маркером
            block = (title + "\n" + text).strip() + "\n"
            ftxt.write(block)
            ftxt.write("\n<<<DOC_END>>>\n")

            doc_id = f"{n:06d}"
            (docs_dir / f"{doc_id}.txt").write_text(block, encoding="utf-8")
            meta = {
                "id": doc_id,
                "url": doc.get("url"),
                "source": doc.get("source"),
                "title": title,
                "char_count": len(text),
                "word_count": doc.get("word_count"),
            }
            fmeta.write(json.dumps(meta, ensure_ascii=False) + "\n")
            total_chars += len(text)
            n += 1

    stats = {
        "documents": n,
        "total_text_chars": total_chars,
        "avg_chars_per_doc": (total_chars / n) if n else 0,
        "texts_file": str(texts_path),
        "docs_dir": str(docs_dir),
    }
    (out / "export_stats.json").write_text(
        json.dumps(stats, ensure_ascii=False, indent=2), encoding="utf-8"
    )
    print(json.dumps(stats, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()