# HTTPS pack (M14): `std/https.n3`

Real TLS from the **system OpenSSL**, loaded at runtime by declared
base name (`libssl.so.3` / `libssl.dylib` / `libssl-3-x64.dll`).
No home-grown cryptography, nothing vendored, nothing linked at build
time. Absent OpenSSL → defined error `https_unavailable`.
General C11 only; requires the `network` capability when declared.

```nod3
import "std/https.n3";
capabilities network;
fn main() -> int {
    let r: map = https_get("https://example.com/", 5000);
    print(r["ok"], r["value"]["status"], len(r["value"]["body"]));
    return 0;
}
```

API (same result shape and limits as `std/http.n3`):

- `https_get(url, timeout_ms)`, `https_post(url, body, timeout_ms)` —
  system trust store.
- `https_get_ca(url, timeout_ms, ca_file)`,
  `https_post_ca(url, body, timeout_ms, ca_file)` — trust exactly one
  PEM CA file (private CA / local test server).
- `https_request(method, url, body, timeout_ms, ca_file)` —
  method `GET|POST|PUT|DELETE|HEAD`; `ca_file` `""` = system store.
- Value `{status, headers, body}`; any status is success. Body
  ≤ 256 KiB, head ≤ 32 KiB, request body ≤ 32 KiB, redirects ≤ 5,
  chunked and Content-Length framing, `Connection: close`.
- **Verification is always on and cannot be disabled**: certificate
  chain against the trust store/CA file, hostname against the
  certificate (`SSL_set1_host`), SNI sent. A redirect from `https://`
  to `http://` is the error `redirect_downgrade`, never followed.
- Errors: `https_unavailable`, `tls_verify_failed` (bad chain,
  self-signed without its CA, hostname mismatch),
  `tls_handshake_failed`, `tls_ca_invalid`, `dns_failed`,
  `connect_failed`, `timeout`, `closed`, `response_too_large`,
  `binary_unsupported`, `invalid_url`, `malformed_response`,
  `too_many_redirects`, `redirect_downgrade`, `request_too_large`,
  `invalid_timeout`. `timeout_ms` bounds each socket operation
  (connect/handshake/send/each read), not DNS, not the whole
  exchange (declared, same as the TCP builtins).
- No cookies/auth helpers, no streaming, no client certificates, no
  HTTP/2 (declared limits).

Builtin underneath: `try_https_request(method, host, port, path,
body, timeout_ms, ca_file)` → raw response `str`; `std/https.n3`
parses it with the `std/http.n3` framing rules. Capability
(blocco C): a non-empty `ca_file` is a file read — under a
capability declaration it must lie under a `file_read` root
(`capability_denied` otherwise, so `capabilities network;`
alone cannot load an arbitrary PEM or probe its existence);
`""` (system store) is always allowed, rootless `file_read`
keeps its any-path meaning (the way to name an absolute CA
path, which a rooted check always denies), and legacy programs
without a declaration are unchanged.

Measured locally (this machine, `bench/m14_packs_bench.py`, median of
3, process startup included): 30 GETs against a local TLS server with
CA verification on both sides — NOD3 0.102 s, Python `urllib` 0.194 s.
Equivalent program: NOD3 15 lines, Python 8 lines (Python is shorter;
NOD3's win is the declared `network` capability and defined errors,
not brevity). Evidence: `tests/m14_packs_integration.py` (self-signed
rejection without CA, success with declared CA, hostname mismatch,
downgrade refusal).
