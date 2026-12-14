<div align="center">
  <img src="assets/brand/foundation-icon.svg" width="112" alt="Foundation logo">
  <h1>Foundation Build</h1>
  <p><strong>One command from source to a verified, reusable build.</strong></p>
</div>

Foundation Build is the workspace and package workflow for Foundation projects. It creates a
package lock when one is absent, fetches and verifies its exact dependencies, runs the compiler,
and reuses a content-addressed artifact only after its digest passes verification.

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

Native provider sources and libraries pass through to the compiler. Repeat either option when a
project needs more than one input or library:

```sh
./build/foundation build path/to/project \
  --native path/to/provider.c \
  --native-link ssl \
  --native-link crypto
```

Native input contents and link names are part of the build cache key.

`FOUNDATION_BUILD_CACHE` selects the artifact cache. Without it, Foundation Build uses
`~/.cache/foundation/build`. A failed compiler run is never published, and a cache entry whose
artifact digest does not match is rejected.

### Target builds and libraries

Pass the build platform, LLVM triple, sysroot and Clang driver to the compiler:

```sh
foundation build path/to/project -o build/app \
  --target linux --triple aarch64-unknown-linux-gnu \
  --sysroot /path/to/arm64-sysroot --cc /path/to/clang
```

`--target` also applies to package resolution. Set it explicitly when the
package platform differs from the host, or declare the platform in the package
manifest. `--compiler` selects `foundationc`; `--cc` selects the native C driver
it invokes. When installed together, `foundation` can find `foundationc` in the
same directory.

```sh
foundation build path/to/library --library shared -o build/library
foundation build path/to/library --library static --pic -o build/library-pic
```

The output is the compiler's library bundle directory. Put native link
dependencies in the manifest. `--library` takes a package path; regular
workspace builds still check members marked as libraries. Library bundles and
explicit target toolchains bypass the executable artifact cache.

### Build reports

```sh
./build/foundation build path/to/project --explain --timings
```

`--explain` prints whether the artifact cache was bypassed, missed the current
input fingerprint, or supplied a verified artifact. The fingerprint includes the
compiler version, backend, project tree and native inputs. A miss reports the
key it looked for. The cache keeps artifacts by key, so the report has no
per-file history of changes between builds.

`--timings` writes wall-clock milliseconds to stderr for dependency preparation,
fingerprinting, cache lookup, artifact verification/publication and the compiler
invocation, as applicable. Workspace builds include per-member times and a
workspace wall-clock total. Members can overlap when `--jobs` exceeds one.

A compiler that supports `FOUNDATION_BUILD_TIMINGS` also reports its frontend,
emission and native link times. On Linux and macOS it reports the compiler
process's peak resident memory. This figure excludes the native compiler and
linker subprocesses. Existing SDKs still get the outer build timings.

Dependencies declared against the `foundation` registry are downloaded before resolution. Set
`FOUNDATION_REGISTRY_URL` or pass `--registry URL` to select the server. The compiler reports the
requirements and selects compatible versions; Foundation Build does not parse manifests or
implement semantic-version rules.

Once a lock exists, normal commands keep its selected versions and use verified packages from the
local mirror without contacting the registry. Update compatible versions explicitly:

```sh
./build/foundation package update path/to/project --registry http://127.0.0.1:8080
```

On Linux and macOS, LLVM builds can reuse machine code for unchanged source modules as well.
Foundation stores the native objects under `llvm` in the build cache when the selected Clang and
LLD support ThinLTO. `--no-cache` disables both forms of caching.

## Workspaces

A `foundation.workspace` file names the projects that belong to one build:

```text
format foundation.workspace/v1
member api services/api
member worker services/worker
```

A member that is a library, with no `main`, adds `library` after its path:

```text
format foundation.workspace/v1
member core core library
member daemon daemon
```

`build` and `install` check a library member instead of linking it. `check` and `test` treat it
like any other member. Tests run in their member's directory, so fixture paths are relative to the
package.

The member list does not duplicate package dependencies. Each project's `foundation.package`
remains the only dependency declaration, and `foundationc` remains responsible for resolving it.

Build independent members in parallel with a fixed worker count:

```sh
./build/foundation build path/to/workspace -o build/workspace --jobs 4
```

Member output is printed in name order even when builds finish in another order. `check` and
`test` accept the same workspace path and `--jobs` option.

## Install

Install one executable under a selected prefix:

```sh
./build/foundation install path/to/project --name app --prefix ~/.local
```

For a workspace, each member name becomes its executable name:

```sh
./build/foundation install path/to/workspace --prefix ~/.local --jobs 4
```

Installation builds through the verified artifact cache, writes a pending file, and replaces the
destination only after the complete artifact is available. The default prefix is `~/.local`.

## Check and test

```sh
./build/foundation check path/to/project
./build/foundation test path/to/project
```

Each command creates a missing lock, fetches missing locked packages, and verifies the package
graph before invoking the matching compiler operation. Compiler output and diagnostic codes pass
through unchanged. `check` accepts executable and library packages, including library members of a
workspace.

## Core traces

Run `foundation core-trace <core> <executable>` on Linux to read Foundation stack frames saved
in an x86-64 or AArch64 core. Use the executable that produced the core. The command can read
the frames from a stripped executable and prints the recovered chain for each thread.

## Packages

Foundation Build exposes the package commands owned by the active compiler:

```sh
./build/foundation package init path/to/project example.project
./build/foundation package prepare path/to/project
./build/foundation package update path/to/project --offline
./build/foundation package update path/to/project
./build/foundation package resolve path/to/project
./build/foundation package fetch path/to/project
./build/foundation package check path/to/project
./build/foundation package verify path/to/project
./build/foundation package inspect path/to/project
./build/foundation package prune path/to/project
./build/foundation package export path/to/project -o build/package --format rust
```

`prepare` runs the dependency preparation used by `foundation build`. It fetches and verifies
the packages selected by an existing lock, or resolves a lock if one is missing. Use `update`
to select newer compatible versions. Other package commands pass through to `foundationc package`.
Use `--compiler path` to select a compiler explicitly.

## Publish with GitHub

Push the package commit to a public GitHub repository, then run this from the checkout:

```sh
foundation registry publish . --description "An example Foundation package"
```

Publishing requires Git and GitHub CLI. Foundation reuses the active GitHub login or starts the
browser login. It snapshots the exact public commit, opens a pull request against the index, and
prints its URL. The version becomes available after the index maintainers merge the pull request
and the catalog workflow publishes it. The source repository remains the package store.

Search and download public packages with Git, without signing in:

```sh
foundation registry search example
foundation registry versions example.package
foundation registry info example.package 1.0.0
foundation registry documentation example.package 1.0.0
foundation registry download example.package 1.0.0 -o path/to/package
```

For projects that declare dependencies from the `foundation` registry, build, check, and test use
the same catalog. Use `foundation package update path/to/project` to resolve new versions.
The download must match the package digest in the index and, for a locked project, in its lock.

The default registry is `github:mirkobrombin/foundation-registry`. Use `--registry` or
`FOUNDATION_REGISTRY_URL` to select another index or a self-hosted Foundation Registry. For the
HTTP service, publish with its token and address:

```sh
FOUNDATION_REGISTRY_TOKEN='publisher-token' \
  foundation registry publish . --registry http://127.0.0.1:8080
```

## License

Foundation Build is distributed under either the [MIT License](LICENSE-MIT) or the
[Apache License 2.0](LICENSE-APACHE), at your option.
