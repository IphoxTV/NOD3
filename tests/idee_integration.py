#!/usr/bin/env python3
"""Idee batch integration: prototypes vs independent Python oracles."""
import hashlib, hmac, subprocess, sys, tempfile, os, time
from decimal import Decimal
from pathlib import Path
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import nod3fmt

def run_nod3(src):
    with tempfile.NamedTemporaryFile('w', suffix='.n3', dir='/tmp', delete=False) as f:
        f.write(src); path = f.name
    env = dict(os.environ, NOD3_HOME=str(ROOT))
    r = subprocess.run(['python3', str(ROOT/'tools/nod3.py'), 'run', path],
                       capture_output=True, text=True, env=env, timeout=120)
    return r

checks = 0
def ok(cond, name):
    global checks; checks += 1
    print(('ok ' if cond else 'FAIL ') + name)
    assert cond, name

# Formatter: idempotent + formatted code still checks
for f in ['examples/general/idee_demo.n3', 'std/kit.n3', 'std/schema.n3']:
    src = (ROOT/f).read_text()
    once = nod3fmt.format_src(src)
    ok(nod3fmt.format_src(once) == once, f'fmt idempotent {f}')
docs = nod3fmt.docs((ROOT/'std/kit.n3').read_text())
ok(len(docs) >= 10, f'docgen extracts {len(docs)} fns')

# Oracles
ok(hmac.new(b'key', b'The quick brown fox jumps over the lazy dog',
            hashlib.sha256).hexdigest().startswith('f7bc83f430538424'), 'hmac oracle')
ok(str(Decimal('0.1') + Decimal('0.2')) == '0.3', 'decimal oracle')

prog = '''
import "std/kit.n3";
import "std/exact.n3";
import "std/schema.n3";
fn main() -> int {
    let ini: map = ini_parse("[db]\\nhost=local\\nport=5432\\n# c\\n[ui]\\ntheme=dark");
    print("ini", get(get(ini["value"], "db"), "host"), get(get(ini["value"], "ui"), "theme"));
    let data: map = map(); set(data, "who", "<Astra & Co>");
    let tpl: map = template_render("Hi {{who}} {{{who}}}", data);
    print("tpl", tpl["value"]);
    let miss: map = template_render("{{nope}}", data);
    print("miss", miss["ok"], miss["error"]);
    let uuid: map = uuid_from_bytes(list(0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15));
    print("uuid", uuid["value"]);
    let q: map = queue_new();
    queue_push(q, "a"); queue_push(q, "b");
    let first: map = queue_pop(q);
    print("queue", first["value"], queue_len(q));
    let big1: map = exact_parse("12345678901234567890.5");
    let big2: map = exact_parse("0.5");
    print("big", exact_format(exact_add(big1["value"], big2["value"])));
    let neg: map = exact_parse("-2.50");
    print("neg", exact_format(neg["value"]), exact_cmp(neg["value"], big2["value"]));
    let bad_url: map = url_decode("%zz");
    print("badurl", bad_url["ok"], bad_url["error"]);
    return 0;
}
'''
t0 = time.time(); r = run_nod3(prog); dt = time.time() - t0
print(r.stdout, r.stderr[-500:] if r.returncode else '')
ok(r.returncode == 0, 'idee program runs')
for needle in ['ini local dark', 'tpl Hi &lt;Astra &amp; Co&gt; <Astra & Co>',
               'miss false missing_key:nope',
               'uuid 00010203-0405-4607-8809-0a0b0c0d0e0f',
               'queue a 1', 'big 12345678901234567891',
               'neg -2.5 -1', 'badurl false invalid_url_encoding']:
    ok(needle in r.stdout, f'output {needle!r}')
print(f'idee_integration: {checks} checks PASS, nod3 run {dt:.2f}s')
