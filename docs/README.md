# jihoop-boot

Rebuild the Jihoop compiler with a C toolchain and compare the executable bytes.

- [Check seeds](start.md)
- [Examples](#examples)

## Guides

- [Compare files](compare.md) ![](@/jihoop/review.svg) Match the source revision to bundled seeds or three compiler release files.
- [Build from C](build.md) ![](@/jihoop/chip.svg) Keep the translated C source and inspect each stage of the build.
- [Read the result](scope.md) ![](@/jihoop/board.svg) Understand the two compilations, their assumptions and the limits of a match.

## Examples

Run inside jihoop-boot on x86-64 Linux. Review both source trees before building. The candidate is only read for comparison.

### Bundled seeds

```sh
./verify ../jihoop

# Repeat with Clang
CC=clang ./verify ../jihoop
```

A successful comparison prints a digest for each match. [Get started →](start.md)

### Release files

```sh
./verify ../jihoop /path/to/release
```

Point the second argument at the directory containing both Linux binaries and the WebAssembly file. [Compare files →](compare.md)

### Inspect generated C

```sh
mkdir -p out
cc -std=c11 -O2 src/*.c -o out/jihoop-boot
out/jihoop-boot ../jihoop/compiler/main.jhp > out/compiler.c
```

Inspect `out/compiler.c` after a successful translation. [Build from C →](build.md)

## Resources

- [Translator scope](translator.md) See the supported subset and implementation files.
- [Troubleshooting](troubleshooting.md) Check version mismatches and missing files.
- [GitHub ↗](https://github.com/jihoop-lang/jihoop-boot) Browse the jihoop-boot source, examples and test plan.
