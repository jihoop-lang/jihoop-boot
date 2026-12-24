# What a byte match establishes

This is [diverse double-compiling](https://dwheeler.com/trusting-trust/)
for a self-hosting release. The first compilation translates the reviewed
compiler source to C and builds it with the host toolchain. The second
runs that C-built compiler on the same Jihoop source with the release
target and flags. Only this second result must equal the candidate.
No candidate or earlier release binary is executed.

Agreement provides evidence against a binary-only modification under the
assumptions that the source implements the intended compiler, the independent
translation preserves the behavior needed for this build and the host tools
and comparison are trustworthy. Review both source trees. Run the check on
an isolated host for unfamiliar code. The temporary directory is not a sandbox.
This check cannot establish source safety or defend against a compromised host.

## Trace the build

```text
Jihoop source → C translator → C compiler → stage0
Jihoop source → stage0 → rebuilt compiler
rebuilt compiler ↔ candidate
```
