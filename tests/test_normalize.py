from crawler import normalize_url


def test_removes_tracking_params():
    assert normalize_url("https://example.com/a?utm_source=x&b=2") == "https://example.com/a?b=2"


def test_removes_trailing_slash():
    assert normalize_url("https://example.com/a/") == "https://example.com/a"


def test_keeps_root_slash():
    assert normalize_url("https://example.com/") == "https://example.com/"


def test_sorts_query():
    assert normalize_url("https://example.com/a?b=2&a=1") == "https://example.com/a?a=1&b=2"


def test_lowercases_scheme_and_host():
    assert normalize_url("HTTPS://Example.COM/A") == "https://example.com/A"


def test_drops_fragment():
    assert normalize_url("https://example.com/a#section") == "https://example.com/a"


def test_keeps_ref_removed():
    # 'ref' в TRACKING_PARAMS — должен убираться
    assert normalize_url("https://example.com/a?ref=abc") == "https://example.com/a"