# Build without a seed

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
[runtime.h](../src/runtime.h) for Linux system calls and division traps.
The final compiler uses Jihoop's own code generator and startup code.

## Which binary runs?

The C compiler builds the translator and then stage0. Stage0 builds the new native compiler. The version command above runs only this new binary. Use [the verifier](compare.md) to compare existing candidates without running them.
