# Design

bloody_v8 gives Blood programs the V8 C++ API, with an API shape close to rusty_v8.

Status: all milestones are done, with Blood 0.0.28 and rusty_v8 158.1.0. CI runs the tests on
Linux x86-64, Linux arm64, macOS arm64 and Windows x86-64. Statements marked **[verified]** were
tested at least on Linux x86-64. The rest is still a plan.

## Goals

1. Match the V8 API closely, using rusty_v8's names wherever Blood allows it.
2. Add no overhead beyond the C ABI call. Do not force persistent handles.
3. Reject handle misuse at compile time, as rusty_v8 does.
4. Let users add the package without building V8.

Out of scope for now: CRDTP and isolates that move between threads.

## Layers

| Layer | Contents |
|---|---|
| `v8` | Safe public API: `Isolate`, `Scope`, `Local<T>`, `Global<T>`, `Context`, ... |
| `v8.Sys` | `extern service` declarations for the C ABI |
| `v8.RawMemory` | `extern service` for memory shared by address |
| `v8.RawIsolate` | `extern service` for entering an isolate by address |
| `shim.c`, `inspector.c`, ... | Adapters where Blood cannot call the C ABI directly |
| `stubs.c` | Stubs for unused hooks |
| `librusty_v8.a` | V8 and rusty_v8's `binding.cc` |
| `libbloody_v8_temporal.a` | Temporal implementation that V8 calls |

### Reuse rusty_v8's C ABI

rusty_v8's `binding.cc` already exposes about 750 `v8__*` C functions, and its prebuilt archive
contains them. Blood can link that archive and call them. **[verified]** So we do not write our own
C++ binding layer. This saves the most work, and each release can track one rusty_v8 release.

The archive is not self-contained. It expects these symbols from the Rust side:

- **`temporal_rs_*` (258 symbols).** They come from the `temporal_capi` crate. `native/temporal`
  builds it as a static library, at the version in rusty_v8's `Cargo.lock`. **[verified]**
- **Callback hooks.** rusty_v8 implements methods of C++ classes in Rust. Our C files implement those
  for serializers, garbage-collected objects, the inspector and custom platforms, and call the
  program's `@c_fn`s. Those for CRDTP are stubs that end the process, and no public API may reach
  them.

The risk is that this ABI is internal to rusty_v8 and changes without notice. We pin an exact
version, and `tools/gen-sys.py` derives `v8.Sys` from the C++ definitions of that version, so CI
notices a changed signature. If this becomes a burden, we fork
`binding.cc`.

### Distribution

Blood has no equivalent of `build.rs`, so V8 cannot be built during `blood build`. Prebuilt
archives are the only practical default. Blood's `Ffi.archives` downloads them by URL and SHA-256.

It accepts only `.tar.gz` and `.zip`, while rusty_v8 publishes `.a.gz`. The "Native release"
workflow therefore repackages the archive with `libbloody_v8_temporal.a` and the license files, and uploads it to
this repository's GitHub Releases.

A separate project can add the repository as a Git dependency and link V8 from an empty cache.
**[verified]** The releases named `native-v*` hold only these archives; they are not versions of the
package.

Targets: `linux-x64`, `linux-arm64`, `macos-arm64` and `windows-x64`. Building V8 from source in CI can
come later, when we need different build flags.

### Windows

The differences are in the C files, so the Blood code is the same everywhere. **[verified]**

- **Returned handles.** MSVC returns a `v8::MaybeLocal` through a hidden pointer. Callbacks that return
  one go through `thunks.c`, so that the program writes the same `@c_fn` on every system. Each kind
  has room for 64 different callbacks.
- **C runtime.** V8's objects ask for the static runtime, and Blood links the dynamic one.
  `tools/fetch-v8.sh` blanks that request in the archive. Both runtimes in one program would have
  two heaps.
- **Unpacking.** Blood runs the first `tar` in PATH. Git Bash has GNU tar there, which takes the `C:` of
  a path for a host name and hangs, so CI runs the tests from PowerShell.
- **Locks and virtual tables.** `lock.c` uses `SRWLOCK`, and a virtual table written in C has one
  destructor entry instead of two.

## Safe API

### Scopes and `Local<T>`

Blood has no lifetime parameters. A struct field of type `view T` keeps its lender borrowed, and
that is enough to model `Local<'s, T>`:

```blood
pub struct Local<T> { priv raw: Raw, priv scope: view Anchor }
```

Scopes are entered through a closure, which guarantees that they close in order:

```blood
isolate.scope { s =>
    let a = v8.String.new(s, "outer")
    s.nested { s => v8.String.length(a) }
}
```

`Scope` has two fields that exist for the checker:

- `anchor` is a view of a local variable in the function that opened the handle scope. Each `Local`
  copies that view, so it cannot outlive the scope, but it does not borrow the `Scope` itself.
- `open` counts the inner scopes that are open. Opening one writes it, and making a handle reads it.
  Blood's `mut` conflicts apply only to the places a callee changes, so without this write the
  compiler lets a closure allocate through an outer scope. The handle would then live in the inner
  handle scope but have the lifetime of the outer one.

`Scope`, `TryCatch`, `Escape` and `ReturnValue` are `linear`. Blood copies a plain struct of such
fields on `let kept = s`, and the copy escapes both rules.

| Case **[verified]** | Result |
|---|---|
| Use an outer `Local` inside a nested scope, and again after it | accepted |
| Return a `Local` from its scope, or store it in an outer variable | `view_escapes` |
| Create a handle through the outer scope while an inner one is open | `call_aliases` |
| Open a second root scope on an isolate that is in use | `call_aliases` |
| Keep a copy of a `Scope`, `TryCatch`, `Escape` or `ReturnValue` | refused, with different codes |
| Forget to dispose of an `Isolate` or reset a `Global` (`linear`) | `linear_not_consumed` |

V8 allocates in the innermost handle scope, so every operation that makes a handle takes the scope
as an argument, even where rusty_v8 needs none.

`enter` and `try_catch` do not open a handle scope, as in rusty_v8. Even so, Blood refuses to return
a `Local` from their closures. Wrap them in `escapable` and use `Escape.set`.

Blood's ownership checker has known gaps, so each rule has a program in `compile_fail/`, and CI
checks that the compiler refuses it for the expected reason.

### Other types

- **Type hierarchy:** marker traits such as `IsValue`. Operations of `Value` and `Object` are generic
  methods of `Local<T>`, so they need no conversion. Operations of one class are functions such as
  `v8.Map.size`, because all methods of `Local` share one set of names. **[verified]**
- **`Global<T>`:** a `linear` struct that must be reset explicitly, before or after its isolate is
  disposed. **[verified]**
- **Failures:** operations that can throw return `Option`, as in rusty_v8. `TryCatch` is a closure
  scope. V8 keeps its address, so the shim allocates it on the heap. **[verified]**
- **`Weak<T>`:** also `linear`. A finalizer is a `@c_fn` that receives a `u64` of the caller's
  choice. **[verified]**
- **Snapshots:** `Isolate.create_blob` consumes the isolate. It traps if a `Global` or `Weak`
  remains, because V8 would abort with a less helpful message.
- **Serializers:** the delegate is a set of optional `@c_fn`s. Shared buffers and Wasm modules
  need a `SharedTable`, which several serializers can use. **[verified]**
- **Raw memory:** no `std.Unsafe`. Blood forbids it in downloaded packages. Pointer reads go
  through the C files or slices. Sharing memory by address cannot be checked, so it needs a second
  capability, `v8.RawMemory`, which a program must provide on purpose. **[verified]**
- **Callbacks of other libraries:** V8 passes the isolate to its callbacks, but an event loop does not.
  `v8.raw_isolate_scope` takes its address. The compiler cannot check that the isolate exists, that
  the thread is right, or that no outer scope is in use, so this needs the capability
  `v8.RawIsolate`. **[verified]**
- **Garbage-collected objects:** Blood has no destructors or tracing that C++ could call. So an object
  is a C++ object with a `u64` for the program, a finalizer, and numbered members that the
  garbage collector traces. Numbers can also be in the memory of the object, which needs no box of
  `std.hot` and no finalizer. It also has a tag, by which the program tells its own types apart. **[verified]**
- **Inspector and microtask queues:** handles are `linear`. Disposing of the isolate ends what they
  refer to, and the handles stay harmless. A `MicrotaskQueue` itself is only an address. Each use
  compares it with the living queues of the isolate. **[verified]**
- **Platforms:** V8 calls the callbacks on any thread. A task is a `linear` value that can outlive its
  isolate: `Task.run` checks the isolate and refuses a task of an earlier one at the same address.
  `v8.dispose` refuses to run while an isolate, a backing store or a compiled module exists.
  **[verified]**

### Callbacks from JavaScript

A plain `fn` value cannot carry `needs`, so it cannot call V8. A `@c_fn` can, and its address is
available through an `extern service` operation. JavaScript calling Blood this way works.
**[verified]**

This costs users more than rusty_v8 does: every callback needs an exported C name, an `ffi` block in
the user's package and a symbol declaration. It works from a separate package, as `examples/hello`
shows. **[verified]** An alternative is one `@c_fn` dispatcher in this package with an integer ID
passed as function data, and a user-supplied `match` on it.

`FunctionCallbackInfo` is a plain value that is valid only during the call. The compiler does not
stop a callback from storing it, so `v8.callback_scope` relies on the caller here.

A Blood trap inside a callback ends the process, as a panic does in rusty_v8. **[verified]**

## Milestones

1. **Foundation.** Done: four targets, prebuilt archives and CI.
2. **Core.** Done: platform, `Isolate`, scopes, `Local`, `Global`, `Context`, `Script`, `TryCatch`,
   primitives and strings, with compile-fail tests for the scope rules.
3. **Embedding.** Done: `Object`, `Array`, `Function`, templates, callbacks, accessors,
   interceptors, `Promise`, microtasks, `ArrayBuffer`, backing stores, `External` and weak handles.
4. **Runtime features.** Done: ES modules, synthetic modules, dynamic import, snapshots, code cache,
   serializers and Wasm compilation.
5. **Tooling.** Done: inspector, custom platforms, garbage-collected objects, fast API calls, heap
   tools, and the remaining APIs that Deno uses.

The README lists the smaller gaps.

Each feature brings the matching tests from rusty_v8's `tests/test_api.rs`, under the same names.

## Versioning

Use rusty_v8's major version, which is Chrome's. The minor and patch versions are our own. Pin one Blood version with `toolchain`. Blood is
pre-alpha and makes breaking changes, so upgrade Blood and V8 in separate changes.

## Open questions

- Is one exported C function for each callback acceptable, or is the dispatcher worth it?
- Does `needs { v8.Sys }` in every user function signature need a friendlier wrapper service?
- How do `Isolate` and scopes interact with Blood's structured concurrency? V8 isolates are
  single-threaded, and Blood tasks may move between threads.
