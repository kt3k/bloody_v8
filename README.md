# bloody-v8

V8 bindings for the [Blood](https://github.com/anomalyco/blood) language, modeled on
[rusty_v8](https://github.com/denoland/rusty_v8).

This is an early version. It runs on Linux x86-64 only, and the API will change. It is not
packaged for use as a downloaded dependency yet.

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

| rusty_v8 | bloody-v8 |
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

Not bound yet: external strings, property interceptors and accessors, backing stores, snapshots,
code cache, dynamic import, weak handles, serializers, Wasm streaming, and the inspector.

## Development

You need Blood 0.0.28, Clang 16 or newer, Cargo and Python 3.

```sh
tools/fetch-v8.sh             # downloads V8 and builds the Temporal library into lib/
blood test
tools/check-compile-fail.py
blood run hello.main
```

`src/sys.blood` is generated from rusty_v8's `src/binding.cc`. To bind another function, add its
name to `tools/gen-sys.py` and run the script.

[docs/design.md](docs/design.md) explains the design. Tests ported from rusty_v8 keep its names, so
you can compare them with its `tests/test_api.rs`.

## License

MIT. Parts are ported from rusty_v8, which is copyright the Deno authors.
