# Compare the bundled seeds

Use x86-64 Linux, GCC or Clang with C11 and libc headers, a POSIX shell and standard Linux utilities. Only compressed seeds need gzip. Review both source trees. Place matching Jihoop sources beside jihoop-boot. Run inside jihoop-boot on an isolated host for unfamiliar code.

```sh
./verify ../jihoop
```

Look for a digest for each match and a zero exit status. The check depends on the reviewed source, translator and host tools. It cannot establish that the source itself is safe.

[Troubleshooting](troubleshooting.md)
