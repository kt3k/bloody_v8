# Design

bloody-v8 gives Blood programs the V8 C++ API, with an API shape close to rusty_v8.

Status: proposal. Statements marked **[verified]** were tested in a throwaway spike with Blood
0.0.28 and the rusty_v8 158.1.0 release archive on Linux x86-64. The rest is still to be tested.

## Goals

1. Match the V8 API closely, using rusty_v8's names wherever Blood allows it.
2. Add no overhead beyond the C ABI call. Do not force persistent handles.
3. Reject handle misuse at compile time, as rusty_v8 does.
4. Let users add the package without building V8.

Out of scope at first: Windows, the inspector, cppgc, fast API calls, CRDTP and custom platforms.

## Layers

| Layer | Contents |
|---|---|
| `v8` | Safe public API: `Isolate`, `HandleScope`, `Local<T>`, `Global<T>`, `Context`, ... |
| `v8.Sys` | `extern service` declarations for the C ABI |
| `shim.c` | Small adapters where Blood cannot call the C ABI directly, and stubs for unused hooks |
| `librusty_v8.a` | V8 and rusty_v8's `binding.cc` |
| `libtemporal_capi.a` | Temporal implementation that V8 calls |

### Reuse rusty_v8's C ABI

rusty_v8's `binding.cc` already exposes about 750 `v8__*` C functions, and its prebuilt archive
contains them. Blood can link that archive and call them. **[verified]** So we do not write our own
C++ binding layer. This saves the most work, and each release can track one rusty_v8 release.

The archive is not self-contained. It expects these symbols from the Rust side:

- **`temporal_rs_*` (258 symbols).** They come from the `temporal_capi` crate. The spike used
  aborting stubs, which is not acceptable in a release: using `Temporal` in JavaScript would kill
  the process. We build the crate as a static library, at the version in rusty_v8's `Cargo.lock`.
- **About 50 callback hooks** for the inspector, serializer delegates, custom platforms, cppgc and
  CRDTP. They start as aborting stubs. Each one is replaced by a Blood `@c_fn` when its feature is
  added. No public API may reach a stub.

The risk is that this ABI is internal to rusty_v8 and changes without notice. We pin an exact
version, and CI compares the declared symbols with the archive. If this becomes a burden, we fork
`binding.cc`.

### Distribution

Blood has no equivalent of `build.rs`, so V8 cannot be built during `blood build`. Prebuilt
archives are the only practical default. Blood's `Ffi.archives` downloads them by URL and SHA-256.

It accepts only `.tar.gz` and `.zip`, while rusty_v8 publishes `.a.gz`. Our release workflow
therefore repackages the archive with `libtemporal_capi.a` and the license files, and uploads it to
this repository's GitHub Releases.

Downloads need those releases to be public. The repository is private for now and will be made
public later. Until then, development and CI fetch the archive with a script into a git-ignored
`lib/` directory and link it through `lib_dirs`. Switching to `Ffi.archives` is a manifest change
and must happen before the first release.

Initial targets: `linux-x64`, `linux-arm64` and `macos-arm64`. Building V8 from source in CI can
come later, when we need different build flags.

## Safe API

### Scopes and `Local<T>`

Blood has no lifetime parameters. A struct field of type `view T` keeps its lender borrowed, and
that is enough to model `Local<'s, T>`:

```blood
pub struct Local<T> { priv raw: Raw, priv scope: view Anchor }
```

Scopes are entered through a closure, which guarantees that they close in order:

```blood
iso.scope { s =>
    let a = s.string("outer")
    s.nested { n => n.text(a) }
}
```

The scope has two separate fields: `anchor`, which handles borrow, and `open`, which `nested`
writes and handle creation reads. Blood's `mut` conflicts apply only to the places a callee
changes, so the checker enforces these rules. **[verified]**

| Case | Result |
|---|---|
| Use an outer `Local` inside a nested scope, and again after it | accepted |
| Return a `Local` from its scope, or store it in an outer variable | `view_escapes` |
| Create a handle through the outer scope while a nested one is open | `call_aliases` |
| Open a second root scope on an isolate that is in use | `call_aliases` |
| Forget to dispose of an `Isolate` (`linear`) | `linear_not_consumed` |

Functions that return a `Local` must not write `from { s }`. That borrows the whole scope and
rejects the first case. Leave `from` out so that Blood infers the `anchor` field.

Blood's ownership checker has known gaps, so each rule needs a compile-fail test in CI.

### Other types

- **Type hierarchy:** marker traits such as `IsValue`, with explicit `l.upcast()`. Blood has no
  `Deref`, so there are no implicit conversions. **[verified]**
- **`Global<T>`:** a `linear` struct that must be reset explicitly.
- **Failures:** operations that can throw return `Option`, as in rusty_v8. `TryCatch` is a closure
  scope. V8 keeps its address, so its storage must not move; test this before settling the API.
- **Raw memory:** no `std.Unsafe`. Blood forbids it in downloaded packages. Pointer reads go
  through the shim or slices.

### Callbacks from JavaScript

A plain `fn` value cannot carry `needs`, so it cannot call V8. A `@c_fn` can, and its address is
available through an `extern service` operation. JavaScript calling Blood this way works.
**[verified]**

This costs users more than rusty_v8 does: every callback needs an exported C name, an `ffi` block in
the user's package and a symbol declaration. An alternative is one `@c_fn` dispatcher in this
package with an integer ID passed as function data, and a user-supplied `match` on it. Prototype
both from a separate consumer package before choosing.

A Blood trap inside a callback ends the process, as a panic does in rusty_v8. **[verified]**

## Milestones

1. **Foundation.** Release workflow, `libtemporal_capi.a`, package manifest, CI on three targets,
   and a hello-world program that links the fetched archive.
2. **Core.** Platform, `Isolate`, scopes, `Local`, `Global`, `Context`, `Script`, `TryCatch`,
   primitives and strings, with compile-fail tests for every scope rule.
3. **Embedding.** `Object`, `Array`, `Function`, templates, callbacks, `External`, `Promise`,
   microtasks and `ArrayBuffer`.
4. **Runtime features.** ES modules, dynamic import, snapshots, code cache, serializers and Wasm.
5. **Tooling.** Inspector, custom platforms, cppgc and fast API calls, as needed.

From milestone 3, port the matching parts of rusty_v8's `tests/test_api.rs`. Write `v8.Sys` by hand
for milestone 2, then generate it from rusty_v8's Rust declarations if the volume justifies it.

## Versioning

Use rusty_v8's major version, which is Chrome's. Pin one Blood version with `toolchain`. Blood is
pre-alpha and makes breaking changes, so upgrade Blood and V8 in separate changes.

## Open questions

- Which callback design do consumer packages find usable?
- Does `needs { v8.Sys }` in every user function signature need a friendlier wrapper service?
- How do `Isolate` and scopes interact with Blood's structured concurrency? V8 isolates are
  single-threaded, and Blood tasks may move between threads.
