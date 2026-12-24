# Translator scope and tests

[lex.c](../src/lex.c) tokenizes the sources. [main.c](../src/main.c) resolves local
imports and includes, collects declarations, lays out records and specializes
single-type arena helpers. [expr.c](../src/expr.c) and [body.c](../src/body.c) lower
expressions and statements, including left-to-right calls, fixed arrays,
callbacks and payload-free matches. The host uses 64-bit pointers, two's
complement integers and arithmetic signed right shifts. The translator expects
well-typed compiler sources with `main(argc: i64, argv: **u8) -> i64`.
It omits general type checking and bounds checks. It evaluates pure
`comptime` calls at runtime. Assembly in the compiler's embedded startup
strings stays literal. Unsupported input may fail or produce incorrect C.

The compiler imports path helpers with local names. In
`import "arena.jhp" { join as concat }`, only `concat` is added to the
importing scope. The original `join` must be public. For a process argument
array like `var args = ["rm", "--", null]`, the first value determines the element
type, so `&args[0]` still has type `**u8` when the last entry is null.

## Check the translator

With jbuild available, run the focused checks below. The integration group
needs the sibling source and seeds. Use the standalone verifier for an
independent check even if jbuild was built with the compiler under review.

```sh
jbuild test unit errors
jbuild test integration/compiler integration/mismatch integration/wasm
```
