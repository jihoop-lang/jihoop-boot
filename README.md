# jihoop-boot

[Manual](https://jihoop-lang.github.io/jihoop-boot/) · [Korean](README.ko.md)

Build the Jihoop compiler from its current source using a system C compiler.
The [translator](docs/translator.md) targets the compiler on
[Jihoop main](https://github.com/jihoop-lang/jihoop/tree/main), including
the regular expression library, interactive prompt and Jihoox image layout.
It needs no Jihoo, Jihoop binary, generated parser, or Git history.

## Compare the seeds

Use x86-64 Linux, GCC or Clang with C11 and libc headers, a POSIX shell
and standard Linux utilities. Put the matching Jihoop source checkout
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

For each CPU the verifier reads `bootstrap/jihoop-x86_64-linux` or
`bootstrap/jihoop-aarch64-linux` directly. If the file is absent, it reads
the older `.gz` archive. Only compressed inputs need gzip.

To verify compiler-only release files, pass both the matching source checkout
and a directory containing `jihoop-x86_64-linux.gz`, `jihoop-aarch64-linux.gz`
and `jihoop.wasm`. This compares all three files, decompressing the Linux
binaries first. The check covers executable bytes, excluding gzip metadata.

```sh
./verify ../jihoop /path/to/release
```

To compare all five targets in one run, put the uncompressed
`jihoop-x86_64-linux`, `jihoop-aarch64-linux`, `jihoop-x86_64-windows.exe`,
`jihoop-aarch64-macos` and `jihoop.wasm` in a single directory. The
`--all` mode requires all five files before rebuilding each target and
comparing every byte. The entire check runs on x86-64 Linux without
executing any of the candidates.

```sh
./verify --all ../jihoop ../jihoop/out/candidates
```

## Build without a seed

These commands keep the intermediate C and the new native compiler for
inspection. Run them from this directory.

```sh
mkdir -p out
cc -std=c11 -O2 src/*.c -o out/jihoop-boot
out/jihoop-boot ../jihoop/compiler/main.jhp > out/compiler.c
cc -std=c11 -O0 -fno-strict-aliasing -Isrc out/compiler.c -o out/stage0
(cd ../jihoop && JIHOOP_LIB="$PWD/lib" ../jihoop-boot/out/stage0 build --offline -O3 --target x86_64 compiler/main.jhp -o ../jihoop-boot/out/jihoop)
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
declarations with one or two type parameters. [expr.c](src/expr.c) and
[body.c](src/body.c) preserve left-to-right evaluation of calls and translate
fixed arrays, slices, callbacks and matches on tagged values.
The host uses 64-bit pointers, two's
complement integers and arithmetic signed right shifts. The translator expects
well-typed compiler sources with `main(argc: i64, argv: **u8) -> i64`.
It omits general type checking and bounds checks. It evaluates pure
`comptime` calls at runtime. Assembly in the compiler's embedded startup
strings stays literal. Unsupported input may fail or produce incorrect C.

Use [Jihoop main](https://github.com/jihoop-lang/jihoop/tree/main) for
development. Put its `out` directory on `PATH`. The integration tests read
`../jihoop` by default. Set `JIHOOP_SOURCE` to use another checkout.
The CI command runs the unit and diagnostic tests, checks the generated C
and exercises formatting with the compiler's arena.

```sh
jihoop build --offline
jihoop ci --offline
```

For seed comparisons, use a revision matching the candidate binaries.
Run `./verify` directly for independent verification. To test the verifier
with matching and deliberately mismatched inputs, run

```sh
jihoop test --offline integration/compiler integration/raw_mismatch integration/mismatch integration/wasm
```

Run `jihoop test --offline integration/all_targets` with all five executables in the
source checkout's `out/candidates` directory.
