# Python equivalent of examples/general/agent_report.n3.
# Same job, no declared intent, no budgets, no audit: this process
# can read/write anywhere the user can, open any socket, run forever.
import csv, json, socket, sys

port = int(sys.argv[1])
with open("data/sales.csv", newline="") as f:
    rows = list(csv.reader(f))[1:]
total = sum(float(r[1]) for r in rows)
best = max(rows, key=lambda r: float(r[1]))
with socket.create_connection(("127.0.0.1", port), timeout=2) as s:
    s.sendall(b"GET /rate HTTP/1.0\r\nHost: 127.0.0.1\r\n\r\n")
    response = b""
    while True:
        chunk = s.recv(4096)
        if not chunk:
            break
        response += chunk
rate = json.loads(response.split(b"\r\n\r\n")[-1])["rate"]
report = (f"rows={len(rows)} total={total:.2f} best={best[0]} "
          f"converted={total * rate:.2f}\n")
with open("out/report.txt", "w") as f:
    f.write(report)
print(report, end="")
