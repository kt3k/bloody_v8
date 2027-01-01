# bloody_v8

V8 bindings for the [Blood](https://github.com/anomalyco/blood) language, modeled on
[rusty_v8](https://github.com/denoland/rusty_v8).

This is an early version, and the API will change. It runs on Linux x86-64, Linux arm64 and macOS
arm64, with V8 15.8.

## Install

You need Blood 0.0.28 and a C compiler that Blood can use. The package is named
`v8`, unlike the repository:

```sh
blood pkg add github:kt3k/bloody_v8@v158.0.0 --name=v8 --allow-ffi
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

### What is missing

- The inspector, CRDTP, custom platforms, cppgc and fast API calls.
- Isolates on several threads: `Locker`, `Unlocker`, `SharedIsolate`, isolate groups and requested
  interrupts.
- Heap limits beyond a total size, GC and near-heap-limit callbacks, heap statistics, heap snapshots
  and the out-of-memory and fatal error handlers.
- External strings, `Eternal`, `TracedReference`, `DictionaryTemplate` and string value views.
- Separate microtask queues, and promise hooks of one context.
- Isolate and context slots, and aligned pointers in internal fields. Use `v8.External` or embedder
  data.
- Control of `eval`, `Atomics.wait` and Wasm code generation.
- The script origin of a function, source map URLs of scripts, the Wasm module cache, source-phase imports and
  compile hints.
- ICU settings such as the default locale.
- Windows.

Memory of array buffers and backing stores is copied in and out, never lent as a slice.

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
