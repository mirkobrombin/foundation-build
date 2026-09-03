# Contributing to Foundation Build

Foundation Build composes the public `foundationc` commands. It does not parse
`foundation.package`, interpret `foundation.lock`, resolve package versions, or reproduce compiler
diagnostics. A change that needs one of those responsibilities belongs in Foundation Lang first.

Source, tests, documentation, commit messages, and review text use English and ASCII. Foundation
source follows the Foundation Code Standard. Keep a signature on one line under 100 columns; when
it does not fit, put `(` at the end of the first line, one parameter on each following line, and
`)` on its own line. Comments document contracts, ownership, failures, concurrency, or security
boundaries. They do not narrate direct code.

## Development workflow

Use a current Foundation SDK and keep generated outputs under `build/`:

```sh
foundationc package resolve .
foundationc imports --write .
foundationc format --write .
foundationc check .
foundationc lint .
foundationc test .
foundationc build . -o build/foundation
```

Before review, repeat imports and formatting with `--check`. Build the example twice with a fresh
`FOUNDATION_BUILD_CACHE`, run the produced executable, then corrupt the cached artifact and confirm
that the next build rejects it.

Tests assert observable behavior. Add a negative case for every new failure boundary. A failed or
cancelled build cannot publish a cache entry. Paths obtained from project input cannot escape a
declared root, and symbolic links are rejected when source identity depends on the traversed tree.
Workspace manifests declare membership only. Dependency edges stay in each member's
`foundation.package`; do not introduce a second package graph. Parallel work must use a bounded
Foundation worker pool, join every submitted task, and produce stable user-visible output.

Use a short Conventional Commit subject such as `feat: cache verified build artifacts` or
`fix: reject incomplete cache entries`. Keep commits subject-only unless a compatibility tradeoff
cannot be read from the diff. Do not add attribution trailers, generated source, or local status
files.

The repositories and services remain private until the maintainer approves a visibility change.
Run the complete publication scrub before any repository, release, artifact, log, or documentation
is shared outside its current boundary.
