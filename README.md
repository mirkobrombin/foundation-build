<div align="center">
  <img src="assets/brand/foundation-icon.svg" width="112" alt="Foundation logo">
  <h1>Foundation Build</h1>
  <p><strong>One command from source to a verified, reusable build.</strong></p>
</div>

Foundation Build is the workspace and package workflow for Foundation projects. It resolves the
package lock, fetches and verifies dependencies, runs the compiler, and reuses a content-addressed
artifact only after its digest passes verification.

The compiler remains the authority for Foundation syntax, package resolution, and native output.
Foundation Build coordinates those operations without maintaining a second parser or package
model.

## Build

Build Foundation Build with a current Foundation SDK:

```sh
foundationc build . -o build/foundation
```

Then build a project:

```sh
./build/foundation build path/to/project -o build/app
```

The LLVM backend is the default. Select the portable C backend when needed:

```sh
./build/foundation build path/to/project -o build/app --backend c
```

`FOUNDATION_BUILD_CACHE` selects the artifact cache. Without it, Foundation Build uses
`~/.cache/foundation/build`. A failed compiler run is never published, and a cache entry whose
artifact digest does not match is rejected.

## Check and test

```sh
./build/foundation check path/to/project
./build/foundation test path/to/project
```

Each command resolves, fetches, and verifies the package graph before invoking the matching
compiler operation. Compiler output and diagnostic codes pass through unchanged.

## Status

The current private development line covers single-project build, check, test, deterministic
source keys, verified artifact caching, and atomic output replacement. Workspace scheduling,
package installation, publishing, and remote registry access are not part of this revision.

## License

Foundation Build is distributed under either the [MIT License](LICENSE-MIT) or the
[Apache License 2.0](LICENSE-APACHE), at your option.
