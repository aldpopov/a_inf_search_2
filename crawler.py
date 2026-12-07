#!/usr/bin/env python3
"""
Поисковый робот для сбора корпуса документов по теме Computer Science.
Запуск: python crawler.py config.yaml
"""
import sys
import time
import hashlib
import logging
import re
from collections import deque
from urllib.parse import urlsplit, urlunsplit, parse_qsl, urlencode, quote
from urllib import robotparser
import xml.etree.ElementTree as ET

import requests
import yaml
from bs4 import BeautifulSoup
from pymongo import MongoClient, UpdateOne
from pymongo.errors import BulkWriteError

TRACKING_PARAMS = {"utm_source", "utm_medium", "utm_campaign", "utm_term",
                    "utm_content", "ref", "fbclid", "gclid", "from"}

NOISE_TAGS = ["script", "style", "noscript", "svg", "iframe"]
NOISE_SELECTORS = [
    "nav", "footer", "header", "aside",
    ".navbox", ".vector-menu", ".mw-editsection", "#toc", ".reference",
    ".comment", ".comments", ".advertisement", ".ad", ".ads",
    ".share", ".social", ".related-posts", ".sidebar", "#disqus_thread",
]

_robots_cache = {}


# ---------- normalization & robots ----------

def normalize_url(url: str) -> str:
    parts = urlsplit(url.strip())
    scheme = parts.scheme.lower() or "https"
    netloc = parts.netloc.lower()
    path = parts.path
    if path != "/" and path.endswith("/"):
        path = path[:-1]
    query_pairs = sorted(
        (k, v) for k, v in parse_qsl(parts.query, keep_blank_values=True)
        if k not in TRACKING_PARAMS
    )
    return urlunsplit((scheme, netloc, path, urlencode(query_pairs), ""))


def allowed_by_robots(session, url, user_agent):
    parts = urlsplit(url)
    base = f"{parts.scheme}://{parts.netloc}"
    rp = _robots_cache.get(base)
    if rp is None:
        rp = robotparser.RobotFileParser()
        try:
            r = session.get(base + "/robots.txt", timeout=10)
            rp.parse(r.text.splitlines())
        except Exception:
            rp.allow_all = True
        _robots_cache[base] = rp
    try:
        return rp.can_fetch(user_agent, url)
    except Exception:
        return True


# ---------- text extraction ----------

def _clean(soup):
    for tag in soup.find_all(NOISE_TAGS):
        tag.decompose()
    for sel in NOISE_SELECTORS:
        for el in soup.select(sel):
            el.decompose()
    return soup


def extract_main_text(html, source_cfg):
    soup = BeautifulSoup(html, "lxml")
    title_tag = soup.find("h1")
    title = title_tag.get_text(strip=True) if title_tag else ""
    _clean(soup)

    container = None
    selector = source_cfg.get("content_selector")
    if selector:
        container = soup.select_one(selector)
    if container is None:
        container = soup.find("article")
    if container is None:
        best, best_len = None, 0
        for c in soup.find_all(["div", "section", "main"]):
            ptext = " ".join(p.get_text(" ", strip=True) for p in c.find_all("p"))
            if len(ptext) > best_len:
                best_len, best = len(ptext), c
        container = best or soup.body or soup

    text = container.get_text(" ", strip=True)
    text = re.sub(r"\s+", " ", text).strip()
    return title, text


# ---------- mongo helpers ----------

def ensure_indexes(db):
    db.documents.create_index("url", unique=True)
    db.frontier.create_index("url", unique=True)
    db.frontier.create_index("status")
    db.documents.create_index("crawled_at")
    db.sources_state.create_index("name", unique=True)


def enqueue_frontier(db, source_name, urls):
    ops = []
    for u in urls:
        nu = normalize_url(u)
        if db.documents.find_one({"url": nu}, {"_id": 1}):
            continue
        ops.append(UpdateOne(
            {"url": nu},
            {"$setOnInsert": {
                "url": nu, "source": source_name,
                "status": "pending", "added_at": int(time.time())
            }},
            upsert=True
        ))
    if ops:
        try:
            db.frontier.bulk_write(ops, ordered=False)
        except BulkWriteError:
            pass


def pop_next_frontier(db):
    return db.frontier.find_one_and_update(
        {"status": "pending"},
        {"$set": {"status": "in_progress", "picked_at": int(time.time())}},
        sort=[("added_at", 1)],
    )


def requeue_stuck(db, stuck_after_seconds=3600):
    threshold = int(time.time()) - stuck_after_seconds
    db.frontier.update_many(
        {"status": "in_progress", "picked_at": {"$lt": threshold}},
        {"$set": {"status": "pending"}},
    )


def get_source_cfg(config, name):
    for s in config["sources"]:
        if s["name"] == name:
            return s
    raise KeyError(name)


# ---------- discovery ----------

def discover_wikipedia(db, source_cfg, session):
    name = source_cfg["name"]
    state = db.sources_state.find_one({"name": name}) or {}
    if state.get("discovery_completed"):
        return
    visited = set(state.get("visited_categories", []))
    queue = deque((f"Category:{c}", 0) for c in source_cfg["root_categories"])
    max_depth = source_cfg.get("max_category_depth", 5)
    api_url, base_url = source_cfg["api_url"], source_cfg["base_url"]
    batch = []

    while queue:
        cat_title, depth = queue.popleft()
        if cat_title in visited:
            continue
        visited.add(cat_title)
        cmcontinue = None
        while True:
            params = {"action": "query", "list": "categorymembers",
                      "cmtitle": cat_title, "cmlimit": "500",
                      "format": "json", "cmtype": "page|subcat"}
            if cmcontinue:
                params["cmcontinue"] = cmcontinue
            try:
                resp = session.get(api_url, params=params, timeout=20)
                data = resp.json()
            except Exception as e:
                logging.warning("wiki api error for %s: %s", cat_title, e)
                break
            for m in data.get("query", {}).get("categorymembers", []):
                if m.get("ns") == 14:
                    if depth < max_depth:
                        queue.append((m["title"], depth + 1))
                else:
                    batch.append(base_url + quote(m["title"].replace(" ", "_")))
            if len(batch) >= 500:
                enqueue_frontier(db, name, batch)
                batch = []
            cmcontinue = data.get("continue", {}).get("cmcontinue")
            if not cmcontinue:
                break
            time.sleep(1)
        db.sources_state.update_one(
            {"name": name},
            {"$set": {"visited_categories": list(visited)}},
            upsert=True,
        )
    if batch:
        enqueue_frontier(db, name, batch)
    db.sources_state.update_one({"name": name}, {"$set": {"discovery_completed": True}}, upsert=True)

def _parse_sitemap_xml(content: bytes, ns: dict):
    """Возвращает (kind, urls), где kind ∈ {'index', 'urlset', 'unknown'}."""
    try:
        root = ET.fromstring(content)
    except ET.ParseError:
        return "unknown", []

    tag = root.tag.rsplit("}", 1)[-1]  # 'sitemapindex' | 'urlset' | ...
    if tag == "sitemapindex":
        # <sitemap><loc>...</loc></sitemap>
        return "index", [el.text for el in root.findall(".//sm:sitemap/sm:loc", ns)]
    if tag == "urlset":
        # <url><loc>...</loc></url>
        return "urlset", [el.text for el in root.findall(".//sm:url/sm:loc", ns)]
    return "unknown", []


def discover_sitemap(db, source_cfg, session):
    name = source_cfg["name"]
    state = db.sources_state.find_one({"name": name}) or {}
    if state.get("discovery_completed"):
        return

    processed = set(state.get("processed_sitemaps", []))
    ns = {"sm": "http://www.sitemaps.org/schemas/sitemap/0.9"}
    patterns = source_cfg.get("url_include_patterns", [])

    try:
        resp = session.get(source_cfg["sitemap_index_url"], timeout=20)
        kind, locs = _parse_sitemap_xml(resp.content, ns)
        logging.info("[%s] root sitemap kind=%s, %d loc(s)", name, kind, len(locs))
    except Exception as e:
        logging.error("[%s] sitemap index error: %s", name, e)
        return

    if kind == "unknown":
        logging.error("[%s] sitemap is neither <sitemapindex> nor <urlset>", name)
        return

    # Случай 1: плоский sitemap — URL уже на руках, ничего больше качать не надо
    if kind == "urlset":
        urls = [u for u in locs if not patterns or any(p in u for p in patterns)]
        logging.info("[%s] flat sitemap: %d urls total, %d after filter",
                     name, len(locs), len(urls))
        if urls:
            enqueue_frontier(db, name, urls)
        db.sources_state.update_one(
            {"name": name},
            {"$set": {"discovery_completed": True,
                      "processed_sitemaps": list(processed) + [source_cfg["sitemap_index_url"]]}},
            upsert=True,
        )
        return

    # Случай 2: индексный sitemap — как раньше, обходим подкарты
    sub_sitemaps = locs or [source_cfg["sitemap_index_url"]]
    for sm_url in sub_sitemaps:
        if sm_url in processed:
            continue
        try:
            r = session.get(sm_url, timeout=20)
            sm_kind, sm_locs = _parse_sitemap_xml(r.content, ns)
            if sm_kind != "urlset":
                logging.warning("[%s] sub-sitemap %s is %s, skipping",
                                name, sm_url, sm_kind)
                processed.add(sm_url)
                db.sources_state.update_one(
                    {"name": name},
                    {"$set": {"processed_sitemaps": list(processed)}},
                    upsert=True,
                )
                continue
            urls = [u for u in sm_locs if not patterns or any(p in u for p in patterns)]
        except Exception as e:
            logging.warning("[%s] sub-sitemap %s failed: %s", name, sm_url, e)
            continue
        logging.info("[%s] %s: %d urls after filter", name, sm_url, len(urls))
        if urls:
            enqueue_frontier(db, name, urls)
        processed.add(sm_url)
        db.sources_state.update_one(
            {"name": name},
            {"$set": {"processed_sitemaps": list(processed)}},
            upsert=True,
        )
        time.sleep(0.2)

    db.sources_state.update_one({"name": name},
                                {"$set": {"discovery_completed": True}}, upsert=True)

'''def discover_sitemap(db, source_cfg, session):
    name = source_cfg["name"]
    state = db.sources_state.find_one({"name": name}) or {}
    if state.get("discovery_completed"):
        return
    processed = set(state.get("processed_sitemaps", []))
    ns = {"sm": "http://www.sitemaps.org/schemas/sitemap/0.9"}
    try:
        resp = session.get(source_cfg["sitemap_index_url"], timeout=20)
        root = ET.fromstring(resp.content)
        sub_sitemaps = [el.text for el in root.findall(".//sm:sitemap/sm:loc", ns)] or \
                        [el.text for el in root.findall(".//sm:url/sm:loc", ns)]
        if not sub_sitemaps:
            sub_sitemaps = [source_cfg["sitemap_index_url"]]
    except Exception as e:
        logging.error("sitemap index error: %s", e)
        return

    patterns = source_cfg.get("url_include_patterns", [])
    for sm_url in sub_sitemaps:
        if sm_url in processed:
            continue
        try:
            r = session.get(sm_url, timeout=20)
            sm_root = ET.fromstring(r.content)
            urls = [el.text for el in sm_root.findall(".//sm:url/sm:loc", ns)]
        except Exception as e:
            logging.warning("sub-sitemap %s failed: %s", sm_url, e)
            continue
        if patterns:
            urls = [u for u in urls if any(p in u for p in patterns)]
        if urls:
            enqueue_frontier(db, name, urls)
        processed.add(sm_url)
        db.sources_state.update_one(
            {"name": name},
            {"$set": {"processed_sitemaps": list(processed)}},
            upsert=True,
        )
        time.sleep(0.2)
    db.sources_state.update_one({"name": name}, {"$set": {"discovery_completed": True}}, upsert=True)'''


DISCOVERERS = {
    "wikipedia_category": discover_wikipedia,
    "sitemap": discover_sitemap,
}


def discover_all(db, config, session):
    for source_cfg in config["sources"]:
        DISCOVERERS[source_cfg["type"]](db, source_cfg, session)


def discovery_complete(db, config):
    for source_cfg in config["sources"]:
        state = db.sources_state.find_one({"name": source_cfg["name"]}) or {}
        if not state.get("discovery_completed"):
            return False
    return True


# ---------- fetching & saving ----------

def fetch_url(session, url, logic):
    last_exc = None
    for attempt in range(logic.get("max_retries", 3)):
        try:
            return session.get(url, timeout=logic.get("request_timeout", 15))
        except requests.RequestException as e:
            last_exc = e
            time.sleep(2 ** attempt)
    raise last_exc


def process_frontier_item(db, session, item, config):
    url, source_name = item["url"], item["source"]
    source_cfg = get_source_cfg(config, source_name)
    user_agent = config["logic"].get("user_agent", "CSCorpusBot/1.0")

    if not allowed_by_robots(session, url, user_agent):
        db.frontier.update_one({"_id": item["_id"]}, {"$set": {"status": "disallowed"}})
        return

    try:
        resp = fetch_url(session, url, config["logic"])
    except Exception as e:
        db.frontier.update_one({"_id": item["_id"]},
                                {"$set": {"status": "error", "error": str(e), "error_at": int(time.time())}})
        logging.warning("Failed %s: %s", url, e)
        return

    if resp.status_code != 200 or not resp.text:
        db.frontier.update_one({"_id": item["_id"]},
                                {"$set": {"status": "error", "error": f"http {resp.status_code}",
                                          "error_at": int(time.time())}})
        return

    raw_html = resp.text
    title, text = extract_main_text(raw_html, source_cfg)
    word_count = len(text.split())
    if word_count < source_cfg.get("min_words", 0):
        db.frontier.update_one({"_id": item["_id"]},
                                {"$set": {"status": "skipped_short", "word_count": word_count}})
        return

    content_hash = hashlib.sha256(raw_html.encode("utf-8", "ignore")).hexdigest()
    now = int(time.time())
    db.documents.update_one(
        {"url": url},
        {"$set": {
            "url": url, "source": source_name, "raw_html": raw_html,
            "title": title, "text": text, "word_count": word_count,
            "char_count": len(text), "content_hash": content_hash,
            "crawled_at": now, "content_updated_at": now,
            "http_status": resp.status_code, "version": 1,
        }},
        upsert=True,
    )
    db.frontier.delete_one({"_id": item["_id"]})
    logging.info("Saved %s (%d words)", url, word_count)


def get_stale_documents(db, recrawl_cfg):
    threshold = int(time.time()) - recrawl_cfg.get("interval_days", 14) * 86400
    limit = recrawl_cfg.get("batch_size", 50)
    return list(db.documents.find({"crawled_at": {"$lt": threshold}})
                .sort("crawled_at", 1).limit(limit))


def recrawl_document(db, session, doc, config):
    url = doc["url"]
    source_cfg = get_source_cfg(config, doc["source"])
    try:
        resp = fetch_url(session, url, config["logic"])
    except Exception as e:
        db.documents.update_one({"_id": doc["_id"]},
                                 {"$set": {"last_check_error": str(e), "last_checked_at": int(time.time())}})
        return

    now = int(time.time())
    if resp.status_code != 200:
        db.documents.update_one({"_id": doc["_id"]},
                                 {"$set": {"crawled_at": now, "last_checked_at": now,
                                           "http_status": resp.status_code}})
        return

    raw_html = resp.text
    new_hash = hashlib.sha256(raw_html.encode("utf-8", "ignore")).hexdigest()
    update = {"crawled_at": now, "last_checked_at": now, "http_status": resp.status_code}
    if new_hash != doc.get("content_hash"):
        title, text = extract_main_text(raw_html, source_cfg)
        update.update({
            "raw_html": raw_html, "title": title, "text": text,
            "word_count": len(text.split()), "char_count": len(text),
            "content_hash": new_hash, "content_updated_at": now,
            "version": doc.get("version", 1) + 1,
        })
        logging.info("Content changed: %s", url)
    db.documents.update_one({"_id": doc["_id"]}, {"$set": update})


# ---------- main loop ----------

def run(db, config):
    requeue_stuck(db)
    session = requests.Session()
    session.headers.update({"User-Agent": config["logic"].get("user_agent", "CSCorpusBot/1.0")})
    discover_all(db, config, session)

    logic = config["logic"]
    delay = logic.get("delay", 1.0)
    recrawl_cfg = logic.get("recrawl", {})
    last_recrawl_check = 0

    while True:
        item = pop_next_frontier(db)
        if item:
            process_frontier_item(db, session, item, config)
            time.sleep(delay)
            continue

        if not discovery_complete(db, config):
            discover_all(db, config, session)
            continue

        if recrawl_cfg.get("enabled") and time.time() - last_recrawl_check > recrawl_cfg.get("check_every_seconds", 3600):
            stale = get_stale_documents(db, recrawl_cfg)
            if stale:
                for d in stale:
                    recrawl_document(db, session, d, config)
                    time.sleep(delay)
                last_recrawl_check = time.time()
                continue
            last_recrawl_check = time.time()

        logging.info("Idle: nothing to crawl right now, sleeping...")
        time.sleep(logic.get("idle_sleep_seconds", 30))


def load_config(path):
    with open(path, "r", encoding="utf-8") as f:
        return yaml.safe_load(f)


def main():
    if len(sys.argv) != 2:
        print("Usage: python crawler.py <config.yaml>")
        sys.exit(1)
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
    config = load_config(sys.argv[1])
    client = MongoClient(config["db"]["uri"])
    db = client[config["db"]["name"]]
    ensure_indexes(db)
    run(db, config)


if __name__ == "__main__":
    main()