# Web backend (M14 Blocco B): `std/web.n3`

A complete small web backend in pure NOD3 over the M13 TCP server
builtins: routing, methods, headers, query, form/JSON bodies with
limits, signed session cookies, escaping templates, static files
under capability roots, and a cooperative multi-client server that
also runs `std/task.n3` background tasks. Example:
`examples/general/web_app.n3` (94 lines).

```nod3
import "std/web.n3";
capabilities network, file_read "examples";
fn main() -> int {
    let webapp: map = web_app();
    web_secret(webapp, "a-long-random-secret");
    web_static(webapp, "/static/", "examples/general/www");
    web_route(webapp, "GET", "/users/:id", fn(req: map) -> map {
        return web_html(200, web_template("<h1>User {{id}}</h1>",
                                          req["params"]));
    });
    let served: map = web_serve(webapp, "127.0.0.1", 8080, 0, 5000);
    print(served["ok"], served["error"]);
    return 0;
}
```

(`file_read` is required because the static-file handler is
reachable from `web_serve` even when no static route is
registered; root it narrowly as above. `file_write` is not
required unless a handler writes. The server itself writes
nothing.)

## Surface

- `web_app()`, `web_route(app, method, pattern, handler) -> bool`
  (methods GET/POST/PUT/PATCH/DELETE/HEAD/OPTIONS; pattern segments
  are literals or `:param`, one segment, URL-decoded),
  `web_static(app, prefix, root) -> bool`,
  `web_secret(app, secret) -> bool` (at least 16 chars),
  `web_max_body(app, bytes) -> bool` (default 65536, max 262144).
- Handler request: `{method, path, query, headers, body, form,
  json, json_error, params, cookies, session}`. Header names are
  lowercased; `web_header(req, name)` is case-insensitive and
  `web_bearer(req)` extracts a Bearer token (or nil).
  `web_error(status, msg)` is the JSON `{"error": msg}` response.
  Registering a duplicate method+pattern returns false (the first
  route is never silently shadowed); check the bool returns.
  A runtime error inside a handler kills the whole server process
  (exit 2, connection dropped): there is no 500 recovery, so
  validate before indexing. `web_serve` value `errors` counts
  responses with status >= 400. Query and form are
  percent-decoded maps (repeated keys keep the last value);
  malformed encoding is a 400 before the handler runs. A JSON body
  (`Content-Type: application/json`) is parsed into `req["json"]`;
  malformed JSON is `400 {"error":"invalid_json"}`.
- Handler returns a `str` (200 HTML) or a response map:
  `web_text/web_html/web_json(status, ...)`, `web_redirect(loc)`,
  or `{status, body, content_type, headers, session, set_cookie}`.
  Header names/values with CR/LF are rejected (500), so a handler
  cannot smuggle response headers. Wrong method on a known path is
  405 with `Allow`; HEAD falls back to the GET handler with the
  body suppressed; unknown paths are 404.
- Sessions: put a `"session"` map in the response and it is signed
  into the `nod3_session` cookie as
  `base64url(JSON).SHA-256(secret.payload)` (our own
  `std/hash.n3`, `HttpOnly; SameSite=Lax; Path=/`). The next
  request sees it as `req["session"]`. A tampered signature or a
  past `"exp"` epoch yields an empty session, never an error page.
  This is a signed client-side session: the payload is readable by
  the client, so keep secrets out of it.
- `web_template(template, values)`: `{{key}}` HTML-escaped,
  `{{{key}}}` raw, unknown keys empty. `web_escape_html(s)` is
  exported for manual use.
- Static files: text types only (html/css/js/json/svg/txt/md/xml)
  from the declared root under the prefix; traversal (`..`,
  backslash, encoded or not) is 404, binary content is a defined
  415. Reads obey the `file_read` capability roots.
- `web_serve(app, host, port, max_requests, timeout_ms) -> map` and
  `web_serve_tasks(..., tasks)`: value `{served, errors, port}`
  (plus task counters). `max_requests` 0 serves forever; a finite
  count exits cleanly, which is how tests drive it.
- Keep-alive: HTTP/1.1 persistent connections by default
  (`Connection: close` opts out; HTTP/1.0 needs an explicit
  keep-alive header), pipelined requests dispatched in order,
  idle deadline `timeout_ms` after each request. Once the first
  byte of a request arrives the deadline becomes absolute:
  trickling bytes do not extend it (slow-loris bound).
- Streaming: `web_stream(status, chunks, content_type)` sends
  chunked transfer encoding; chunks are already in memory, so
  head, chunks and terminator go out coalesced in one send
  (identical bytes on the wire).
- WebSocket: `web_ws_route(app, pattern, handler)`; the handler
  receives `(msg, req)` and returns a str reply, nil for no reply,
  or false to close. RFC 6455: masked client frames enforced,
  fragmentation reassembly, ping->pong, close handshake, payload
  cap 262144 per message (single frame or fragmented total,
  enforced from the header alone: close 1009), binary messages
  delivered as str when representable (else close 1003).
  Protocol violations are defined closes, never hangs: RSV bits,
  unmasked frames, non-minimal length encodings, fragmented or
  oversized control frames, unknown opcodes, continuation misuse
  and invalid close codes get 1002. A frame pipelined into the
  handshake segment is HTTP 400 (wait for the 101). Invalid
  UTF-8 in a text frame is not separately validated (no 1007):
  representable bytes are delivered as-is. Handshake SHA-1 is
  `std/hash.n3` `sha1_bytes`; frames ride the binary TCP builtins
  `try_tcp_send_bytes`/`try_tcp_recv_bytes` (General-only).
- Multi-core: `python tools/nod3_serve.py --workers N -- prog.n3
  [args]` runs N isolated worker processes on one port
  (SO_REUSEPORT, kernel balancing; declared channel =
  `NOD3_WORKER_ID`/`NOD3_WORKERS` env). No shared memory.

## Server model and limits

One process, cooperative: up to 60 clients held at once, readiness
by `try_poll`, each client buffers until its head (≤32 KiB) and
`Content-Length` body (≤ `max_body`, else 413) are complete, then
the handler runs; keep-alive/pipelining/WebSocket clients stay in
the same poll loop. No chunked *requests* (declared, same as M13).
A slow client does not block the others (proven in the integration
test); a slow handler blocks everything, the event-loop contract.
Per-connection deadline is `timeout_ms`: idle after each
completed request/message, absolute from the first byte of a
partial request/frame (408 on expiry for a partial HTTP request,
silent close otherwise). Background tasks run in realtime slices
between polls.

Not included, declared: **no TLS server** (the M14 HTTPS pack is
client-only; terminating TLS needs a server-side pack that does not
exist yet — put a reverse proxy in front), no multipart uploads,
no range requests, no CSRF token helper, no database sessions,
no WebSocket permessage-deflate. `web_serve` uses `try_poll`, so
serving is General-only in practice (PE64 rejects `try_poll` at
compile time); the routing/template/session functions are pure
NOD3.

Compile cost, honestly: importing `std/web.n3` pulls http, json,
hash, encoding, text, task and bytes — the example is 135 functions
and takes ~10 s of C compile for a 384 KB executable. Startup is
then ~4 ms. That trade is declared, not hidden.

## Evidence and measured advantage

`tests/m14_blocco_b_integration.py` drives the example app over real
sockets: template + escaping, form login, signed session read-back
and tamper fallback, JSON echo, malformed JSON 400, static CSS,
traversal 404, 405 + Allow, 404, slow-client concurrency, oversized
body 413, heartbeat background task, clean exit after N requests.
`bench/m14_blocco_b_bench.py`, 300 sequential `GET /api/status`,
new connection each, local Linux 2026-12-12:

| | req/s | startup | notes |
|---|---|---|---|
| NOD3 `web_app.n3` | ~1900–2900 (two runs) | ~4 ms | 384 KB exe, 94-line app |
| Python `http.server` ThreadingHTTPServer | ~1600–1700 | ~1 ms in-process | equivalent JSON handler |

Flask is not installed here; installing it would be the sad
dependency, so the Python arm is the stdlib server, declared.
Throughput is comparable-to-better despite `Connection: close` on
both sides; the durable advantages are the single executable, the
capability declaration bounding what the server process may touch,
and sessions/templates/routing included with no package installs.
