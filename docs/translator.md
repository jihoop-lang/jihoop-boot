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

## Current compiler

The translator targets the constructs used by Jihoop main. The following
examples come from the compiler and standard library in Jihoop 0.35.0.

- A `verified fn` emits the function body. Jihoop checks `requires` and
  `ensures` clauses. The C translator omits them and provides no proof.
- Regex instructions use cases such as `Class(*Range, bool)`. A `match`,
  `if let` or `while let` pattern can bind individual values or discard
  them with `_`. A local binding can take its value from a `match` arm.
- In `let n = read(count)?`, a failure returns early with the original
  error even if the caller returns a different success type. The JSON
  reader passes a result to a generic function with `|> result_or(-1)`.
- A `for` loop over a cursor calls `next` on a copy until it gets `None`.
  Inclusive integer ranges such as `low..=high` visit the upper endpoint.
  A chained comparison like `0 <= cp < 128` evaluates the middle operand once.
- A function or loop body can defer direct calls taking a single pointer.
  The translator saves the argument at each `defer` and evaluates the
  return value before cleanup. A loop release also runs on `break` and
  `continue` while the function's cleanup waits until return.
- The terminal driver uses `signature`, `implements` and private fields.
  Layout follows the imported records. Interface checks and access control
  belong to Jihoop. Completion callbacks pass their captured values and
  typed arguments to a generated C function. A lambda without captures
  can provide an ordinary function pointer, as in map key comparisons.
- Counted `str` literals preserve embedded zeroes. Equality compares lengths
  and bytes. Indexed loops visit slices or arrays in order. A local
  constant string keeps its pointer and byte count after a branch.
- Native code and proof fragments borrow short `[]i64` or `[]str` arguments.
  Each element is evaluated once in order. Earlier revisions using
  `format(mem, f"...")` append escaped braces, integers, C strings and
  counted text with the source arena.
- The Jihoox launch record uses `offset_of`. The image layout function
  returns a fixed array by value.
- The assembler can use a local binding or a sequence of expressions in
  a conditional arm. Only the selected arm runs.

## Earlier compiler sources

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
  and compares scalar fields, ignoring padding. For slices of integers or
  pointers it compares lengths and elements. Nested records and array
  fields are outside this comparison subset.
- A case of `Option(T)` or `Result(T, E)` carries at most one value. The
  function's result type determines the types of generic constructors.
  A nested `match` can bind that value in a qualified case such as
  `input.Err(e)`, or ignore it with `_`. A final `match` or `if`/`else`
  returns the selected arm's value.

## Check the translator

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
