#!/usr/bin/env python3
"""Расчёт статистики корпуса по требованиям ДЗ №1."""
import sys
import yaml
from pymongo import MongoClient


def main():
    config = yaml.safe_load(open(sys.argv[1], encoding="utf-8"))
    client = MongoClient(config["db"]["uri"])
    db = client[config["db"]["name"]]

    pipeline = [
        {"$group": {
            "_id": "$source",
            "count": {"$sum": 1},
            "avg_word_count": {"$avg": "$word_count"},
            "avg_char_count": {"$avg": "$char_count"},
            "avg_raw_size": {"$avg": {"$strLenBytes": "$raw_html"}},
            "min_raw_size": {"$min": {"$strLenBytes": "$raw_html"}},
            "max_raw_size": {"$max": {"$strLenBytes": "$raw_html"}},
            "total_raw_size": {"$sum": {"$strLenBytes": "$raw_html"}},
            "total_char_count": {"$sum": "$char_count"},
        }}
    ]
    rows = list(db.documents.aggregate(pipeline))
    total_docs = sum(r["count"] for r in rows)

    print(f"{'Источник':<20}{'Кол-во':>10}{'Avg words':>12}{'Avg chars':>12}"
          f"{'Avg raw KB':>12}{'Min raw KB':>12}{'Max raw KB':>12}")
    for r in rows:
        print(f"{r['_id']:<20}{r['count']:>10}{r['avg_word_count']:>12.0f}"
              f"{r['avg_char_count']:>12.0f}{r['avg_raw_size']/1024:>12.1f}"
              f"{r['min_raw_size']/1024:>12.1f}{r['max_raw_size']/1024:>12.1f}")

    print(f"\nВсего документов: {total_docs}")
    total_raw = sum(r["total_raw_size"] for r in rows)
    total_text = sum(r["total_char_count"] for r in rows)
    print(f"Суммарный размер raw html: {total_raw/1024/1024:.1f} MB")
    print(f"Суммарный размер выделенного текста: {total_text/1024/1024:.1f} MB")
    print(f"Средний размер документа (raw): {total_raw/total_docs/1024:.1f} KB")
    print(f"Средний объём текста (chars): {total_text/total_docs:.0f}")


if __name__ == "__main__":
    main()