# Maintaining jihoop-boot

This repository has its own maintenance policy. The workspace directive to
proactively improve dependencies and other projects does not apply here.
Keep changes local unless the user explicitly requests cross-project work.
Report relevant issues in sibling projects separately.

## Keep the verifier small and auditable

Read [README.md](README.md) and check Git status before editing. Preserve
existing work. If the supported compiler still bootstraps correctly and
there is no concrete security or correctness issue, leave the code alone.

- Fix demonstrated security, correctness or bootstrap compatibility problems.
  Explain the failure and make the smallest change that addresses it.
- Extend the translated subset only when the compiler or a source file it
  uses actually requires the construct. A new Jihoop language feature alone
  is no reason to implement it here.
- Avoid speculative features, optimization work, unrelated refactoring and
  new dependencies. Keep the translator in C11 for x86-64 Linux.

## Preserve independent verification

Keep the standalone path usable with the system C toolchain, a shell and
standard Linux utilities. Keep Jihoop-built tools, generated tables and
previous compiler binaries out of that path. Never execute a candidate.
Compare every byte and fail on any mismatch. Investigate differences
without modifying the candidate or weakening the comparison.

## Check relevant behavior

Add a focused regression case in `tests/` for each behavior change.
Use `jihoop test unit errors` for translation and diagnostics. For comparison
failures, use `jihoop test integration/mismatch integration/wasm`.

After changing translation or verification, run `./verify` directly against
the matching sibling Jihoop checkout. The development check
`jihoop test integration/compiler` also exercises the rebuild. Use the direct
command for independent verification to keep the test runner outside the trust chain.
