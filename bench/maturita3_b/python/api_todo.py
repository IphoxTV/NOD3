#!/usr/bin/env python3
import base64
import hashlib
import hmac
import html
import json
import re
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, unquote, urlparse

SECRET = b"segreto-di-test-lungo-abbastanza"
todos = []
next_id = 1
errori = 0


def sign(session):
    payload = base64.urlsafe_b64encode(
        json.dumps(session, separators=(",", ":")).encode()
    ).rstrip(b"=").decode()
    sig = hashlib.sha256(SECRET + payload.encode()).hexdigest()
    return f"{payload}.{sig}"


def read_session(cookie):
    try:
        raw = dict(p.split("=", 1) for p in cookie.split("; "))[
            "nod3_session"]
        payload, sig = raw.rsplit(".", 1)
        want = hashlib.sha256(SECRET + payload.encode()).hexdigest()
        if not hmac.compare_digest(sig, want):
            return {}
        pad = "=" * (-len(payload) % 4)
        return json.loads(base64.urlsafe_b64decode(payload + pad))
    except Exception:
        return {}


class Handler(BaseHTTPRequestHandler):
    head_only = False
    def log_message(self, *args):
        pass

    def send_json(self, status, value, cookie=None):
        global errori
        if status >= 400: errori += 1
        body = json.dumps(value, separators=(",", ":")).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        if cookie:
            self.send_header(
                "Set-Cookie",
                f"nod3_session={cookie}; HttpOnly; SameSite=Lax; Path=/")
        self.end_headers()
        if not self.head_only:
            self.wfile.write(body)

    def send_text(self, status, body, ctype="text/plain; charset=utf-8"):
        global errori
        if status >= 400: errori += 1
        data = body.encode()
        self.send_response(status)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def body_json(self):
        n = int(self.headers.get("Content-Length") or 0)
        raw = self.rfile.read(n) if n else b""
        if "application/json" in (self.headers.get("Content-Type") or ""):
            try:
                return json.loads(raw or b"null"), None
            except ValueError:
                return None, "invalid_json"
        return None, None

    def route(self, method):
        global next_id
        u = urlparse(self.path)
        path, query = u.path, {k: v[-1] for k, v in
                               parse_qs(u.query).items()}
        m = re.fullmatch(r"/todos/([^/]+)", path)
        known = path in ("/health", "/todos", "/login", "/me", "/admin") or m or \
            re.fullmatch(r"/pagina/[^/]+", path)
        if method == "GET" and path == "/health":
            return self.send_json(200, {"ok": True})
        if method == "GET" and path == "/todos":
            f = query.get("done")
            out = [t for t in todos if f is None
                   or (f == "true") == t["done"]]
            return self.send_json(200, out)
        if method == "POST" and path == "/todos":
            body, err = self.body_json()
            if err:
                return self.send_json(400, {"error": err})
            if not isinstance(body, dict) or not isinstance(
                    body.get("title"), str) or not body["title"].strip():
                return self.send_json(400, {"error": "invalid_title"})
            todo = {"id": next_id, "title": body["title"], "done": False}
            next_id += 1
            todos.append(todo)
            return self.send_json(201, todo)
        if m and method in ("GET", "PUT", "DELETE"):
            tid = int(m.group(1)) if m.group(1).isdigit() else -1
            todo = next((t for t in todos if t["id"] == tid), None)
            if todo is None:
                if method == "PUT":
                    self.body_json()
                return self.send_json(404, {"error": "not_found"})
            if method == "GET":
                return self.send_json(200, todo)
            if method == "DELETE":
                todos.remove(todo)
                return self.send_json(200, {"deleted": tid})
            body, err = self.body_json()
            if err:
                return self.send_json(400, {"error": err})
            if not isinstance(body, dict) or not isinstance(
                    body.get("done"), bool):
                return self.send_json(400, {"error": "invalid_done"})
            todo["done"] = body["done"]
            return self.send_json(200, todo)
        if method == "POST" and path == "/login":
            n = int(self.headers.get("Content-Length") or 0)
            form = {k: v[-1] for k, v in parse_qs(
                self.rfile.read(n).decode()).items()}
            user = form.get("user", "")
            if not user:
                return self.send_json(400, {"error": "invalid_user"})
            return self.send_json(200, {"user": user},
                                  cookie=sign({"user": user}))
        if method == "GET" and path == "/me":
            session = read_session(self.headers.get("Cookie") or "")
            return self.send_json(200, {"user": session.get("user")})
        if method == "GET" and path == "/admin":
            auth = self.headers.get("Authorization") or ""
            if auth != "Bearer segreto-admin":
                return self.send_json(401, {"error": "unauthorized"})
            return self.send_json(200, {"admin": True,
                                        "todos": len(todos)})
        m2 = re.fullmatch(r"/pagina/([^/]+)", path)
        if method == "GET" and m2:
            nome = html.escape(unquote(m2.group(1)))
            return self.send_text(200, f"<h1>Ciao {nome}</h1>",
                                  "text/html; charset=utf-8")
        if known:
            body = b"method not allowed"
            self.send_response(405)
            self.send_header("Content-Type",
                             "text/plain; charset=utf-8")
            self.send_header("Allow", "GET")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            global errori
            errori += 1
            return
        return self.send_text(404, "not found")

    do_GET = lambda s: s.route("GET")
    do_POST = lambda s: s.route("POST")
    do_PUT = lambda s: s.route("PUT")
    do_DELETE = lambda s: s.route("DELETE")

    def do_HEAD(self):
        self.head_only = True
        self.route("GET")


def main():
    porta = int(sys.argv[1]) if len(sys.argv) > 1 else 18080
    max_req = int(sys.argv[2]) if len(sys.argv) > 2 else 0
    server = ThreadingHTTPServer(("127.0.0.1", porta), Handler)
    served = 0
    if max_req:
        for _ in range(max_req):
            server.handle_request()
            served += 1
    else:
        server.serve_forever()
    print("served true nil")
    print("richieste", served, "errori", errori, "porta", porta)
    return 0


if __name__ == "__main__":
    sys.exit(main())
