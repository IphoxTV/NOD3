from urllib.parse import urlparse
def http_get(url):
    if url.startswith("https://"):
        return "https_unsupported"
    parsed = urlparse(url)
    if parsed.scheme != "http" or not parsed.netloc:
        return "invalid_url"
    return "not_attempted"
print("error", http_get("https://example.com/"))
print("error", http_get("notaurl"))
