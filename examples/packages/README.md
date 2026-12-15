# Registry example

Two packages (`demo-lib`, `demo-app` depending on it) and a consumer
program. Full walkthrough in `../../docs/PACKAGES.md` ("Offline registry"
section). Short version, from the repo root:

```sh
python tools/nod3pkg.py registry init /tmp/nod3-reg --key /tmp/nod3-reg.key --signing ed25519
python tools/nod3pkg.py registry add examples/packages/demo-lib --registry /tmp/nod3-reg --key /tmp/nod3-reg.key
python tools/nod3pkg.py registry add examples/packages/demo-app --registry /tmp/nod3-reg --key /tmp/nod3-reg.key
python tools/nod3pkg.py registry install demo-app --registry /tmp/nod3-reg --key /tmp/nod3-reg.key.pub --project examples/packages/consumer
python tools/nod3.py run examples/packages/consumer/main.n3   # ciao registro!
```

The consumer install writes `.nod3/` + `nod3.lock.json` next to
`main.n3`; delete them to reset the example.
