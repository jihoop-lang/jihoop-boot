# Compare seeds and release files

Check that the source revision matches the compiler files and fits the [translator's supported subset](translator.md).

## Choose a toolchain and inputs

Use x86-64 Linux, GCC or Clang with C11 and libc headers, a POSIX shell,
gzip and standard Linux utilities. Put the matching Jihoop source checkout
beside this directory. From here, run

```sh
./verify
CC=clang ./verify ../jihoop
```

The second command repeats the comparison with Clang. Set `CC` to a single
executable. The [verifier](../verify) copies only the compiler, libraries and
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
