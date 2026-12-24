# Troubleshooting

## Executable bytes differ

Keep the candidate unchanged. Check that the compiler sources correspond to the exact release and inspect local edits. The translator targets Jihoop 0.14.1 at `fa4c61d`. Treat any mismatch as a failed verification.

## Release files cannot be found

Pass a directory as the second argument. It must contain `jihoop-x86_64-linux.gz`, `jihoop-aarch64-linux.gz` and `jihoop.wasm`. Linux binaries are compared after decompression.

[Compare the bundled seeds](start.md) · [Reference](https://github.com/jihoop-lang/jihoop-boot/blob/main/README.md)
