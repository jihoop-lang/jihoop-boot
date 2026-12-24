# jihoop-boot

[Manual](https://jihoop-lang.github.io/jihoop-boot/) · [한국어](README.ko.md)

Build the Jihoop compiler from its current source using a system C compiler.
The translator covers the subset used by [Jihoop 0.16.0](https://github.com/jihoop-lang/jihoop/commit/b6fe6cd07626e579a24c594bb8b8083e6f2d340d),
including the [renamed imports and argument arrays](docs/translator.md)
in the portable path and process libraries.
It needs no Jihoo, Jihoop binary, generated parser, Git history or jbuild.

## Compare the seeds

Use x86-64 Linux, GCC or Clang with C11 and libc headers, a POSIX shell,
gzip and standard Linux utilities. Put the matching Jihoop source checkout
beside this directory. From here, run

```sh
./verify
CC=clang ./verify ../jihoop
```

The second command repeats the comparison with Clang. Set `CC` to a single
executable. The [verifier](verify) copies only the compiler, libraries and
proof source trees to a private temporary directory. It prints a digest of
each matching executable and returns nonzero on any failure. Changes to
the compiler since the seeds were cut may legitimately change the bytes.

To verify compiler-only release files, pass both the matching source checkout
and a directory containing `jihoop-x86_64-linux.gz`, `jihoop-aarch64-linux.gz`
and `jihoop.wasm`. This compares all three files, decompressing the Linux
binaries first. The check covers executable bytes, excluding gzip metadata.

```sh
./verify ../jihoop /path/to/release
```

## Build without a seed

These commands keep the intermediate C and the new native compiler for
inspection. Run them from this directory.

```sh
mkdir -p out
cc -std=c11 -O2 src/*.c -o out/jihoop-boot
out/jihoop-boot ../jihoop/compiler/main.jhp > out/compiler.c
cc -std=c11 -O0 -fno-strict-aliasing -Isrc out/compiler.c -o out/stage0
(cd ../jihoop && ../jihoop-boot/out/stage0 build --offline -O3 --target x86_64 compiler/main.jhp -o ../jihoop-boot/out/jihoop)
out/jihoop --version
```

The translator can also write to a new file supplied as its second argument.
Discard partial output if translation fails. The generated C uses
[runtime.h](src/runtime.h) for Linux system calls and division traps.
The final compiler uses Jihoop's own code generator and startup code.

## What the comparison establishes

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

## Scope and tests

[lex.c](src/lex.c) tokenizes the sources. [main.c](src/main.c) resolves local
imports and includes, collects declarations, lays out records and specializes
single-type arena helpers. [expr.c](src/expr.c) and [body.c](src/body.c) lower
expressions and statements, including left-to-right calls, fixed arrays,
callbacks and payload-free matches. The host uses 64-bit pointers, two's
complement integers and arithmetic signed right shifts. The translator expects
well-typed compiler sources with `main(argc: i64, argv: **u8) -> i64`.
It omits general type checking and bounds checks. It evaluates pure
`comptime` calls at runtime. Assembly in the compiler's embedded startup
strings stays literal. Unsupported input may fail or produce incorrect C.

With jbuild available, run the focused checks below. The integration group
needs the sibling source and seeds. Use the standalone verifier for an
independent check even if jbuild was built with the compiler under review.

```sh
jbuild test unit errors
jbuild test integration/compiler integration/mismatch integration/wasm
```
