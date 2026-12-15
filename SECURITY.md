# Security policy

## Reporting

Report suspected vulnerabilities privately to the maintainer
(the maintainer) through the repository's private reporting channel if
enabled, or by direct contact — not in a public issue. Include:
affected version/commit, platform/backend, a minimal `.n3` program
or command sequence that reproduces it, and the observed vs
expected behavior. The current public version is a pre-release
preview (`2.3.0-rc.7-dev`), not a 1.0; the code is
Apache-2.0 licensed (`LICENSE`/`NOTICE`) and provided "AS IS"
without warranties, as the license states. Response times are
best-effort, with no SLA.

## What counts as a security bug here

NOD3's security surface is the declared-control machinery. These
are vulnerabilities, not feature requests:

- A program reading/writing/networking outside its declared
  `capabilities` roots, or escaping a root via symlink, `..`,
  case/encoding tricks, or race.
- An `intent agent` program exceeding its declared budgets
  (time/ops/memory/output) without a mechanical refusal, or
  producing effects missing from the audit log.
- Memory unsafety in generated code or the runtime reachable from
  a valid NOD3 program (buffer overflow, use-after-free, type
  confusion between General and PE64 semantics beyond the
  divergences declared in `docs/TARGETS.md`).
- Signature/registry verification bypass in the package tooling
  (`docs/PACKAGES.md`).

## Declared non-goals / boundaries (not vulnerabilities)

- **No capability declaration = legacy full access.** The sandbox
  is opt-in by design; a program that declares nothing runs with
  the user's full permissions, like a C program. This is stated in
  the README and `docs/TARGETS.md`.
- No TLS web server (HTTPS pack is client-only); terminating TLS
  is the reverse proxy's job.
- The package registry is self-hosted (signed, read-only over
  HTTP on a LAN, or offline mirror). There is no public registry;
  running one is an operator decision.
- Produced executables depend on the system C library; OS-level
  sandboxing (seccomp, containers, user accounts) remains the
  operator's layer, complementary to declared capabilities.
