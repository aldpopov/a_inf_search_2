import time
from crawler import pop_next_frontier, requeue_stuck, enqueue_frontier


def test_pop_next_frontier_marks_in_progress(test_db):
    enqueue_frontier(test_db, "test", ["https://example.com/a"])
    item = pop_next_frontier(test_db)
    assert item is not None
    assert item["url"] == "https://example.com/a"
    doc = test_db.frontier.find_one({"url": "https://example.com/a"})
    assert doc["status"] == "in_progress"
    assert "picked_at" in doc


def test_pop_next_frontier_returns_none_when_empty(test_db):
    assert pop_next_frontier(test_db) is None


def test_requeue_stuck_returns_old_in_progress_to_pending(test_db):
    enqueue_frontier(test_db, "test", ["https://example.com/a"])
    pop_next_frontier(test_db)
    test_db.frontier.update_one(
        {"url": "https://example.com/a"},
        {"$set": {"picked_at": int(time.time()) - 7200}},
    )
    requeue_stuck(test_db, stuck_after_seconds=3600)
    doc = test_db.frontier.find_one({"url": "https://example.com/a"})
    assert doc["status"] == "pending"


def test_requeue_stuck_keeps_fresh_in_progress(test_db):
    enqueue_frontier(test_db, "test", ["https://example.com/a"])
    pop_next_frontier(test_db)
    requeue_stuck(test_db, stuck_after_seconds=3600)
    doc = test_db.frontier.find_one({"url": "https://example.com/a"})
    assert doc["status"] == "in_progress"


def test_enqueue_skips_already_saved_documents(test_db):
    test_db.documents.insert_one({"url": "https://example.com/saved", "raw_html": "x"})
    enqueue_frontier(test_db, "test", ["https://example.com/saved"])
    assert test_db.frontier.count_documents({"url": "https://example.com/saved"}) == 0


def test_enqueue_is_idempotent(test_db):
    enqueue_frontier(test_db, "test", ["https://example.com/a"])
    enqueue_frontier(test_db, "test", ["https://example.com/a"])
    assert test_db.frontier.count_documents({"url": "https://example.com/a"}) == 1