# Julius (reused code)

- Source: https://github.com/bvschaik/julius, commit `34d1ecd54befb845c0139b371fa8a0438210dac1` (the file's last change:
  `f2efb4e5eca30325949df7b87ec9724a85384a95`)
- License: GNU AGPL-3.0 (Julius's `LICENSE`, the same license as this project's `LICENSE`)
- Taken from a local clone of the repository at that commit (`git show <commit>:<path>`).

| File here | Julius file | SHA256 of the Julius file | Changes |
|---|---|---|---|
| `src/core/zip.c` | `src/core/zip.c` | `0c265cb6bb9de4b2d6fac8d4f248cc2f1a3f90bd85ad4838fc8434cb5c8a83de` | only a comment with the source and license added at the top |
| `src/core/zip.h` | `src/core/zip.h` | `b0fa34819af3c0926b4dad23c77518b4b10f588e19f540901638ce54ba583114` | as above |

The original files have no copyright header of their own, so only the source comment was added.

`src/core/zip_fast.c` and `zip_fast.h` are this project's own (AGPL-3.0, as the rest of the project): a faster
compressor for the same PKWARE DCL stream (`zip_compress_fast`: a shallow search of at most a few earlier places,
newest first, in place of `zip.c`'s search of every earlier place). It uses `zip.c`'s bit writer and tables, which are
static, so `zip_fast.c` includes `zip.c` and is the file compiled (one copy of `zip_compress` and `zip_decompress`);
`zip.c` itself is unchanged.

`shim/core/log.h` is this project's own: `zip.c` includes Julius's `core/log.h` for its error messages, and this file
stands in for it (the messages are dropped; the callers report a failure themselves).

Used for: reading the save preview of Zeus's saves (the PKWARE DCL "implode" compression of the save's blocks;
`zip_decompress`), and Zeus's autosaves (`zip_compress_fast`, each result checked with `zip_decompress`).
