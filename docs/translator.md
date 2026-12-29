# Translator scope and tests

[lex.c](../src/lex.c) tokenizes the sources. [main.c](../src/main.c) resolves local
imports and includes, collects declarations, lays out records and specializes
declarations with one or two type parameters. [expr.c](../src/expr.c) and
[body.c](../src/body.c) preserve left-to-right evaluation of calls and translate
fixed arrays, slices, callbacks and matches on tagged values.
The host uses 64-bit pointers, two's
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

## Jihoop 0.26.0

The translator handles the following constructs used by the compiler and
its imports. Functions have typed parameters and an explicit result type
when they return a value.

- The range analyzer uses single-line expression bodies such as
  `fn exact_range(n: i64) -> WordRange = word_range(n, n)`. A block can also end in a
  call that terminates the process.
- A `for` loop evaluates the endpoints of a half-open range once, in order,
  or reads the elements of a fixed array. Fixed arrays support `.len`,
  borrowed slices and assignment from `zeroed`.
- The UTF-8 decoder selects an expression with `if comptime T == *u8`
  during specialization. The `str` constructor evaluates a byte pointer
  once and measures the string up to its first zero byte.

- The proof checker uses `BitTerms(T)`, and the standard library defines
  `Map(K, V)`. Each distinct list of type arguments gets its own C declaration.
  Generic calls either give the types explicitly or infer them all from one
  argument, such as a pointer to a map.
- `slice_from` pairs a pointer with a length. A range such as `xs[1..3]`,
  `xs[..3]` or `xs[1..]` shares storage with the original slice. The evaluator
  uses `frame[i..].data` to pass a pointer into a writable frame. Both
  the frame and the start index are evaluated once. A fixed array copied by
  `let saved = w.binders` instead preserves every element for later restoration.
- In `ElfPosition { offset, address: value }`, `offset` reads the local
  binding of the same name. The memory checker compares records such as
  `LifeStep` with `==` and `!=`. The translator saves both operands in order
  and compares scalar fields, ignoring padding. Nested records, arrays
  and slices as fields are outside this comparison subset.
- A case of `Option(T)` or `Result(T, E)` carries at most one value. The
  function's result type determines the types of generic constructors.
  A nested `match` can bind that value in a qualified case such as
  `input.Err(e)`, or ignore it with `_`. A final `match` or `if`/`else`
  returns the selected arm's value.

## Check the translator

For development tests, use [Jihoop 0.26.0](https://jihoop-lang.github.io/jihoop/#install)
or later. The `integration/source` test translates the compiler in
`../jihoop` or `JIHOOP_SOURCE` and checks the result with the C compiler.
The other integration checks need a sibling checkout with matching seeds.
Run `./verify` directly for independent verification.

```sh
jihoop build
jihoop test unit errors integration/source
jihoop test integration/compiler integration/mismatch integration/wasm
```
