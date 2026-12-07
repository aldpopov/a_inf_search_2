import hashlib
import requests
from crawler import recrawl_document, extract_main_text


def _make_session():
    s = requests.Session()
    s.headers["User-Agent"] = "TestBot/1.0 (test@example.com)"
    return s


def _store_doc(test_db, url, html, source="test"):
    content_hash = hashlib.sha256(html.encode("utf-8")).hexdigest()
    test_db.documents.insert_one({
        "url": url, "source": source, "raw_html": html,
        "title": "T", "text": "t", "word_count": 1, "char_count": 1,
        "content_hash": content_hash, "crawled_at": 0, "content_updated_at": 0,
        "http_status": 200, "version": 1,
    })
    return content_hash


def _config_for(source_cfg, base_url):
    return {
        "db": {"uri": "mongodb://localhost:27017", "name": "cs_corpus_test"},
        "logic": {"delay": 0.01, "user_agent": "TestBot/1.0 (test@example.com)",
                  "request_timeout": 5, "max_retries": 1, "idle_sleep_seconds": 1},
        "sources": [source_cfg],
    }


def test_recrawl_does_not_bump_version_when_unchanged(test_db, fake_site):
    site, base = fake_site
    html = "<html><body><article><h1>T</h1><p>" + ("word " * 100) + "</p></article></body></html>"
    site.add("/a", html)

    source_cfg = {"name": "test", "type": "sitemap",
                  "sitemap_index_url": base + "/robots.txt",
                  "content_selector": "article", "min_words": 1}
    cfg = _config_for(source_cfg, base)

    _store_doc(test_db, base + "/a", html)
    doc = test_db.documents.find_one({"url": base + "/a"})
    recrawl_document(test_db, _make_session(), doc, cfg)

    doc2 = test_db.documents.find_one({"url": base + "/a"})
    assert doc2["version"] == 1
    assert doc2["content_hash"] == doc["content_hash"]
    assert doc2["crawled_at"] > 0      # crawled_at обновился
    assert doc2["content_updated_at"] == 0   # content_updated_at НЕ обновился


def test_recrawl_bumps_version_when_changed(test_db, fake_site):
    site, base = fake_site
    html_v1 = "<html><body><article><h1>T</h1><p>old text</p></article></body></html>"
    html_v2 = "<html><body><article><h1>T</h1><p>new text</p></article></body></html>"
    site.add("/a", html_v1)

    source_cfg = {"name": "test", "type": "sitemap",
                  "sitemap_index_url": base + "/robots.txt",
                  "content_selector": "article", "min_words": 1}
    cfg = _config_for(source_cfg, base)

    _store_doc(test_db, base + "/a", html_v1)
    doc = test_db.documents.find_one({"url": base + "/a"})

    # меняем страницу на сервере
    site.add("/a", html_v2)
    recrawl_document(test_db, _make_session(), doc, cfg)

    doc2 = test_db.documents.find_one({"url": base + "/a"})
    assert doc2["version"] == 2
    assert doc2["content_hash"] != doc["content_hash"]
    assert doc2["raw_html"] == html_v2
    assert doc2["content_updated_at"] > 0


def test_recrawl_does_not_update_on_http_error(test_db, fake_site):
    site, base = fake_site
    html = "<html><body><article><h1>T</h1><p>x</p></article></body></html>"
    # страницы /missing нет — 404
    source_cfg = {"name": "test", "type": "sitemap",
                  "sitemap_index_url": base + "/robots.txt",
                  "content_selector": "article", "min_words": 1}
    cfg = _config_for(source_cfg, base)

    _store_doc(test_db, base + "/missing", html)
    doc = test_db.documents.find_one({"url": base + "/missing"})
    recrawl_document(test_db, _make_session(), doc, cfg)

    doc2 = test_db.documents.find_one({"url": base + "/missing"})
    assert doc2["version"] == 1
    assert doc2["http_status"] == 404