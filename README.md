# bloody_v8

V8 bindings for the [Blood](https://github.com/anomalyco/blood) language, modeled on
[rusty_v8](https://github.com/denoland/rusty_v8).

This is an early version, and the API will change. It runs on Linux x86-64, Linux arm64, macOS arm64
and Windows x86-64, with V8 15.8. Blood's own support for Windows is experimental.

## Install

You need Blood 0.0.28 and a C compiler that Blood can use. On Windows, that means LLVM and the Visual
Studio Build Tools with the C++ workload. Run Blood from PowerShell or `cmd` the first time: Blood
unpacks V8 with the `tar` of Windows, and the `tar` of Git Bash hangs instead. The package is named
`v8`, unlike the repository:

```sh
blood pkg add github:kt3k/bloody_v8@v158.3.0 --name=v8 --allow-ffi
```

The first build downloads V8 as a static library and checks its SHA-256. You do not need to build
V8.

## Example

```blood
let isolate = v8.Isolate.new(.{})
defer v8.Isolate.dispose(move isolate)
isolate.scope { s =>
    let context = v8.Context.new(s)
    s.enter(context) { s =>
        let source = v8.String.new(s, "'Hello, ' + 'world!'")
        let script = v8.Script.compile(s, source).get()?
        assert v8.Script.run(script, s).get()?.to_str_lossy(s) == "Hello, world!"
    }?
}?
```

[examples/hello](examples/hello/src/main.blood) is a complete program with a function that
JavaScript calls.

## Differences from rusty_v8

| rusty_v8 | bloody_v8 |
|---|---|
| `v8::scope!(let scope, isolate)` | `isolate.scope { s => ... }`, `s.nested { s => ... }` |
| `ContextScope::new(scope, context)` | `s.enter(context) { s => ... }` |
| `v8::tc_scope!(let tc, scope)` | `s.try_catch { s, tc => ... }` |
| `EscapableHandleScope` | `s.escapable { s, out => out.set(local) }` |
| `array.length()` | `v8.Array.length(array)`; methods of `Value` and `Object` are `local.method()` |
| `Local::<T>::try_from(value)` | `v8.T.try_from(value)`, which returns an `Option` |
| `value.into()` | `local.to_value()`, only where a list or a field needs one type |
| Closures as callbacks | An exported `@c_fn` that calls `v8.callback_scope` |
| `Drop` for `Isolate` and `Global` | `v8.Isolate.dispose`, `v8.Global.reset`; the compiler reports a missing call |

The compiler refuses to keep a local handle after its scope and to create one in an outer scope
while an inner scope is open. [compile_fail](compile_fail) has a program for each rule.

A callback receives a raw `v8.FunctionCallbackInfo`. Pass it to `v8.callback_scope` before the
callback returns and do not keep it: the compiler cannot check that part.

### Features

The aim is a counterpart for everything of rusty_v8 that [Deno](https://github.com/denoland/deno) uses.
Nothing that we know of is missing, but this comes from a comparison of names with Deno's source, which
can overlook a difference in behavior. The package has
scripts, modules and their import phases, templates, snapshots, code caches, serializers, Wasm, fast
API calls, garbage-collected objects (`src/cppgc.blood`), the inspector, heap statistics and limits,
custom platforms, microtask queues, simdutf and ICU settings. Four of them differ in shape:

- **Slots.** A slot of an isolate or a context holds a number. Put any Blood value in a box of
  `std.hot` and store its handle with `Scope.set_data` or `Context.set_embedder_data`.
- **Raw memory.** Bytes of buffers and strings are copied in and out, never lent as a slice. To share
  memory with another C library by address, provide the capability `v8.RawMemory`. The functions in
  `src/raw_memory.blood` need it, and the program vouches for its addresses. So does
  `CFunction.from_address`, which makes a fast function from generated machine code.
- **Entering an isolate by address.** A callback of another C library, such as an event loop, opens a
  scope with `v8.raw_isolate_scope`. It needs the capability `v8.RawIsolate`, because the program
  vouches that the isolate exists and that the thread is right.
- **Traced references.** An object in V8's garbage-collected heap has numbered members and references
  instead of fields of type `Member` and `TracedReference`, and numbered words for plain numbers.

`Intl` needs the data of ICU 78, which V8 does not contain. Pass the contents of `icudtl.dat` to
`v8.Icu.set_common_data_78` before you make an isolate. The `deno_core_icudata` crate, version 0.78,
has this file.

### What is missing

- CRDTP, the protocol dispatcher of the inspector.
- Isolates that move between threads: `Locker`, `Unlocker`, `SharedIsolate` and isolate groups.
- `Eternal`, `DictionaryTemplate` and the resources of external strings.
- Aligned pointers in internal fields. Use `v8.External`.
- Reuse of a detached global object for a new context.
- Custom allocators for array buffers, the stack limit and the source of entropy.
- The handler for a lack of memory, the use counter, and the callbacks for shadow realms and for code
  from strings.
- The script origin of a function, the Wasm module cache and compile hints.
- Windows on arm64.

## Development

You need Blood 0.0.28, Clang 16 or newer and Python 3.

```sh
blood test                    # downloads V8 the first time
tools/check-compile-fail.py
blood run hello.main
```

`src/sys.blood` is generated from rusty_v8's `src/binding.cc`. To bind another function, add its
name to `tools/gen-sys.py` and run the script.

To update V8, run the "Native release" workflow and copy its URLs and checksums to `package.blood`.

To release a version, change `version` in `package.blood` and the tag in the install command above.
After CI passes on `main`, run the "Tag version" workflow.

[docs/design.md](docs/design.md) explains the design. Tests ported from rusty_v8 keep its names, so
you can compare them with its `tests/test_api.rs`.

## License

MIT. Parts are ported from rusty_v8, which is copyright the Deno authors.
