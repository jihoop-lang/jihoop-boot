# Maintaining jihoop-boot

Read the [README](README.md), check `git status` and preserve local edits.

- This verifier has its own maintenance policy. Keep changes local unless
  the user explicitly requests cross-project work. Report other issues separately.
- Change the C11 translator only for demonstrated correctness, security
  or bootstrap needs. Keep verification independent of Jihoop-built tools.
- Never execute a candidate. Compare every byte and fail on any mismatch.

For development, try `jihoop test --offline unit/order errors/unknown`.
After changing translation or verification, run `./verify` directly with
matching Jihoop sources. Push only when authorized. Monitor CI only on request.

Use [AGENTS-full.md](AGENTS-full.md) for
[scope](AGENTS-full.md#keep-the-verifier-small-and-auditable),
[independence](AGENTS-full.md#preserve-independent-verification) and
[regression checks](AGENTS-full.md#check-relevant-behavior).
