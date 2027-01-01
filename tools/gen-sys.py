#!/usr/bin/env python3
"""Writes src/sys.blood from rusty_v8's src/binding.cc and src/shim.c.

Usage: tools/gen-sys.py [--check] PATH_TO_BINDING_CC

Blood does not read C headers, so a wrong hand-written declaration would be undefined behavior
at run time. This script derives each declaration from the C++ definition instead. To bind another
function, add its name to NAMES.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

NAMES = """
Isolate: GetCurrentContext GetEnteredOrMicrotaskContext GetMicrotasksPolicy SetMicrotasksPolicy
  PerformMicrotaskCheckpoint EnqueueMicrotask ThrowException TerminateExecution
  IsExecutionTerminating CancelTerminateExecution Enter Exit LowMemoryNotification
  RequestGarbageCollectionForTesting
HandleScope: CONSTRUCT DESTRUCT
Local: New
Global: New
Data: EQ IsBigInt IsBoolean IsContext IsFixedArray IsFunctionTemplate IsModule IsModuleRequest IsName
  IsNumber IsObjectTemplate IsPrimitive IsPrivate IsString IsSymbol IsValue
Value: IsUndefined IsNull IsNullOrUndefined IsTrue IsFalse IsSymbol IsFunction IsArray IsObject
  IsBigInt IsBoolean IsNumber IsString IsInt32 IsUint32 IsDate IsNumberObject IsNativeError IsRegExp
  IsAsyncFunction IsGeneratorFunction IsPromise IsMap IsSet IsWeakMap IsWeakSet IsWeakRef IsWasmNull
  IsExternal IsArrayBuffer IsSharedArrayBuffer IsArrayBufferView IsTypedArray IsDataView IsProxy
  IsUint8Array IsUint8ClampedArray IsInt8Array IsUint16Array IsInt16Array IsUint32Array IsInt32Array
  IsFloat16Array IsFloat32Array IsFloat64Array IsBigUint64Array IsBigInt64Array
  IsModuleNamespaceObject IsArgumentsObject IsMapIterator
  IsSetIterator IsGeneratorObject StrictEquals SameValue ToString ToDetailString ToNumber ToInteger ToObject
  InstanceOf NumberValue IntegerValue Uint32Value Int32Value BooleanValue TypeOf GetHash
Boolean: New Value
FixedArray: Length Get
PrimitiveArray: New Length Set Get
String: Empty Concat Length Utf8Length WriteUtf8_v2 IsExternal IsOneByte ContainsOnlyOneByte
  StringEquals InternalizeString
Symbol: New For ForApi Description GetAsyncIterator GetHasInstance GetIsConcatSpreadable GetIterator
  GetMatch GetReplace GetSearch GetSplit GetToPrimitive GetToStringTag GetUnscopables GetDispose
  GetAsyncDispose
Private: New ForApi Name
Number: New Value
Integer: New NewFromUnsigned Value
BigInt: New NewFromUnsigned NewFromWords Uint64Value Int64Value WordCount ToWordsArray
Template: Set SetIntrinsicDataProperty SetNativeDataProperty SetLazyDataProperty
ObjectTemplate: New NewInstance InternalFieldCount SetInternalFieldCount SetImmutableProto
  SetAccessorProperty
FunctionTemplate: New GetFunction SetClassName Inherit ReadOnlyPrototype RemovePrototype HasInstance
  PrototypeTemplate InstanceTemplate SetAccessorProperty
Signature: New
Object: New New__with_prototype_and_properties Get GetIndex GetPrototype Set SetIndex SetPrototype
  CreateDataProperty DefineOwnProperty GetIdentityHash GetCreationContext GetConstructorName
  GetOwnPropertyNames GetPropertyNames Has HasIndex HasOwnProperty Delete DeleteIndex
  InternalFieldCount GetInternalField SetInternalField SetIntegrityLevel GetPrivate SetPrivate
  DeletePrivate HasPrivate GetPropertyAttributes GetOwnPropertyDescriptor GetRealNamedProperty
  HasRealNamedProperty GetRealNamedPropertyAttributes PreviewEntries IsCallable IsConstructor
  CallAsFunction CallAsConstructor SetAccessor SetLazyDataProperty
Array: New New_with_elements Length
Map: New Size Clear Get Set Has Delete As__Array
Set: New Size Clear Add Has Delete As__Array
Date: New Parse ValueOf ToISOString ToUTCString
RegExp: New Exec GetSource
JSON: Parse Stringify
Promise: State HasHandler MarkAsHandled Result Catch Then Then2
Promise__Resolver: New GetPromise Resolve Reject
Proxy: New GetHandler GetTarget IsRevoked Revoke
Context: New Enter Exit Global GetSecurityToken SetSecurityToken UseDefaultSecurityToken
Function: New Call NewInstance GetName SetName GetScriptLineNumber GetScriptColumnNumber ScriptId
FunctionCallbackInfo: GetIsolate Data NewTarget This Get Length IsConstructCall GetReturnValue
PropertyCallbackInfo: GetIsolate Data Holder GetReturnValue ShouldThrowOnError
ReturnValue__Value: Set Set__Bool Set__Int32 Set__Uint32 Set__Double SetNull SetUndefined
  SetEmptyString Get
TryCatch: HasCaught CanContinue HasTerminated Exception StackTrace Message Reset ReThrow IsVerbose
  SetVerbose SetCaptureMessage
Exception: RangeError ReferenceError SyntaxError TypeError Error CreateMessage GetStackTrace
  CaptureStackTrace
Message: Get GetSourceLine GetScriptResourceName GetLineNumber GetStackTrace GetStartPosition
  GetEndPosition GetStartColumn GetEndColumn
StackTrace: CurrentStackTrace GetFrameCount GetFrame
StackFrame: GetLineNumber GetColumn GetScriptId GetScriptName GetFunctionName IsEval IsConstructor
Script: GetUnboundScript ScriptId Run
UnboundScript: BindToCurrentContext ScriptId
Module: GetStatus GetException GetModuleRequests SourceOffsetToLocation GetModuleNamespace
  GetIdentityHash ScriptId Evaluate IsGraphAsync IsSourceTextModule IsSyntheticModule
  CreateSyntheticModule SetSyntheticModuleExport
ModuleRequest: GetSpecifier GetPhase GetSourceOffset GetImportAttributes
ArrayBuffer: New__with_byte_length ByteLength Detach IsDetachable WasDetached MaybeNew
  IsResizableByUserJavaScript IsImmutable SetDetachKey
SharedArrayBuffer: New__with_byte_length ByteLength
DataView: New New__with_shared_buffer
TypedArray: Length
ArrayBufferView: Buffer ByteLength ByteOffset CopyContents
Uint8Array: New New__with_shared_buffer
Uint8ClampedArray: New New__with_shared_buffer
Int8Array: New New__with_shared_buffer
Uint16Array: New New__with_shared_buffer
Int16Array: New New__with_shared_buffer
Uint32Array: New New__with_shared_buffer
Int32Array: New New__with_shared_buffer
Float16Array: New New__with_shared_buffer
Float32Array: New New__with_shared_buffer
Float64Array: New New__with_shared_buffer
BigUint64Array: New New__with_shared_buffer
BigInt64Array: New New__with_shared_buffer
"""
# The expansion of `EACH_TYPED_ARRAY` in rusty_v8's src/binding.hpp.
TYPED_ARRAYS = [
    "Uint8Array", "Uint8ClampedArray", "Int8Array", "Uint16Array", "Int16Array", "Uint32Array",
    "Int32Array", "Float16Array", "Float32Array", "Float64Array", "BigUint64Array", "BigInt64Array",
]
FREE = ["Null", "Undefined"]

# Pointer parameters that may be NULL, besides those named `*_or_null`.
NULLABLE = {
    ("Context__New", "templ"), ("Context__New", "global_object"),
    ("Context__New", "microtask_queue"), ("ObjectTemplate__New", "templ"),
    ("FunctionTemplate__New", "c_functions"), ("Symbol__New", "description"),
    ("Private__New", "name"), ("Private__ForApi", "name"), ("ArrayBuffer__Detach", "key"),
    ("String__WriteUtf8_v2", "processed_characters_return"),
    ("Template__SetNativeDataProperty", "setter"), ("Object__SetAccessor", "setter"),
    ("ObjectTemplate__SetAccessorProperty", "getter"), ("ObjectTemplate__SetAccessorProperty", "setter"),
    ("FunctionTemplate__SetAccessorProperty", "getter"),
    ("FunctionTemplate__SetAccessorProperty", "setter"),
}
# Calls that return NULL although the C++ definition does not convert a `MaybeLocal`.
NULL_RESULTS = {
    "TryCatch__Exception", "TryCatch__Message", "TryCatch__ReThrow", "Exception__GetStackTrace",
    "StackFrame__GetScriptName", "StackFrame__GetFunctionName", "Message__GetStackTrace", "ArrayBufferView__Buffer",
    "Object__PreviewEntries", "String__Concat", "bv8_script_compile", "bv8_module_compile",
    "bv8_string_new", "StackTrace__CurrentStackTrace", "bv8_backing_store_new",
}
SCALARS = {
    "bool": "bool", "int": "i32", "int32_t": "i32", "uint32_t": "u32", "int64_t": "i64",
    "uint64_t": "u64", "size_t": "u64", "double": "f64", "MaybeBool": "i32",
}
ENUMS = {
    "MicrotasksPolicy", "KeyCollectionMode", "PropertyFilter", "IndexFilter", "KeyConversionMode",
    "PropertyAttribute", "IntegrityLevel", "ConstructorBehavior", "SideEffectType",
    "RegExp::Flags", "Promise::PromiseState", "Module::Status", "ModuleImportPhase",
    "Isolate::GarbageCollectionType", "Intrinsic", "BackingStoreInitializationMode",
}
STRUCTS = {
    "HandleScope": "HandleScopeBuffer", "ReturnValue<Value>": "ReturnSlot", "Location": "Location",
    "Maybe<bool>": "MaybeBool", "Maybe<double>": "MaybeF64", "Maybe<int64_t>": "MaybeI64",
    "Maybe<uint32_t>": "MaybeU32", "Maybe<int32_t>": "MaybeI32",
    "Maybe<PropertyAttribute>": "MaybeI32",
}
HANDLES = {
    "Isolate": "IsolatePtr", "TryCatch": "TryCatchPtr",
    "FunctionCallbackInfo<Value>": "FunctionCallbackInfo", "Annex": "AnnexPtr",
    "PropertyCallbackInfo<Value>": "PropertyCallbackInfo", "StoreRef": "BackingStorePtr",
}
CALLBACKS = {
    "FunctionCallback": "std.ffi.CFn<fn(v8.FunctionCallbackInfo) -> ()>",
    "AccessorNameGetterCallback": "std.ffi.CFn<fn(v8.Raw, v8.PropertyCallbackInfo) -> ()>",
    "RustAccessorNameSetterCallback":
        "std.ffi.CFn<fn(v8.Raw, v8.Raw, v8.PropertyCallbackInfo) -> ()>",
    "Module::SyntheticModuleEvaluationSteps":
        "std.ffi.CFn<fn(v8.Raw, v8.Raw) -> Option<v8.Raw>>",
    "ResolveModuleCallback":
        "std.ffi.CFn<fn(v8.Raw, v8.Raw, v8.Raw, v8.Raw) -> Option<v8.Raw>>",
}
RESERVED = {"self", "type", "name", "data", "key", "value"}

HEADER = '''/// Declarations of rusty_v8's C ABI. Generated by tools/gen-sys.py; do not edit.
namespace v8

/// The C ABI of V8 and of `src/shim.c`. Provide it at the root of a program: `provide { v8.Sys }`.
pub extern service Sys {
'''


def snake(name):
    name = re.sub(r"(?<=[a-z0-9])(?=[A-Z])", "_", name)
    name = re.sub(r"(?<=[A-Z])(?=[A-Z][a-z])", "_", name)
    return re.sub(r"_+", "_", name).lower()


def split_params(text):
    parts, depth, current = [], 0, ""
    for ch in text:
        depth += (ch in "<(") - (ch in ">)")
        if ch == "," and depth == 0:
            parts.append(current)
            current = ""
        else:
            current += ch
    return [p.strip() for p in parts + [current] if p.strip() and p.strip() != "void"]


def parameter(function, text):
    text = re.sub(r"\buninit_t<(.*)>\*", r"\1*", text.replace("v8::", ""))
    match = re.fullmatch(r"(.*?[\s*&])(\w+)(\[\])?", text)
    if not match:
        raise SystemExit(f"{function}: cannot parse parameter {text!r}")
    ctype, name, array = match[1].strip(), match[2], bool(match[3])
    nullable = name.endswith("_or_null") or (function, name) in NULLABLE
    label = snake(name)
    if label in RESERVED:
        label += "_"
    const = ctype.startswith("const ")
    pointer = ctype.count("*") + array
    base = re.sub(r"\bconst\b|[*&]", "", ctype).strip()
    if base in ("uint64_t", "uint8_t", "char", "void") and pointer:
        element = "u64" if base == "uint64_t" else "u8"
        return f"@ptr {'' if const else 'mut '}{label}: [{element}]", None
    if pointer == 2 or (array and pointer):
        return f"@ptr {label}: [Raw]", None
    if base in SCALARS:
        if pointer and nullable:
            return f"{label}: Option<std.ffi.MutPtr<{SCALARS[base]}>>", None
        return f"{'mut ' if pointer else ''}{label}: {SCALARS[base]}", None
    if base in CALLBACKS:
        callback = CALLBACKS[base]
        return f"{label}: {f'Option<{callback}>' if nullable else callback}", None
    if base in ENUMS and not pointer:
        return f"{label}: i32", None
    if base in STRUCTS:
        return f"mut {label}: {STRUCTS[base]}", None
    handle = HANDLES.get(base, "Raw")
    return f"{label}: {f'Option<{handle}>' if nullable else handle}", None


def result(function, ctype, body):
    ctype = ctype.replace("v8::", "").strip()
    base = re.sub(r"\bconst\b|[*&]", "", ctype).strip()
    if ctype == "void":
        return ""
    if base == "uintptr_t":
        return " -> SlotPtr"
    if base in ENUMS:
        return " -> i32"
    if base in SCALARS and "*" not in ctype:
        return f" -> {SCALARS[base]}"
    if "*" not in ctype and base != "Handle":
        raise SystemExit(f"{function}: cannot translate result {ctype!r}")
    handle = HANDLES.get(base, "Raw")
    maybe = "maybe_local_to_ptr" in body or function in NULL_RESULTS
    return f" -> {f'Option<{handle}>' if maybe else handle}"


def declaration(source, symbol, function):
    match = re.search(
        r"^((?:const |unsigned )?[\w:]+[ *&]+)" + re.escape(symbol) + r"\(([^{;]*?)\)\s*\{",
        source, re.M)
    if not match:
        raise SystemExit(f"{symbol}: not found")
    end = source.find("\n}\n", match.end())
    line_end = source.find("\n", match.end())
    if source[line_end - 1] == "}":
        end = line_end
    body = source[match.end():end]
    params = []
    for text in split_params(" ".join(match[2].split())):
        params.append(parameter(function, text)[0])
    # A slice argument is a (pointer, size_t) pair; join the two C parameters.
    joined = []
    for p in params:
        if joined and joined[-1].startswith("@ptr ") and re.fullmatch(
                r"(length|capacity|elements_len|export_names_len): u64", p):
            joined[-1] = joined[-1][len("@ptr "):]
        else:
            joined.append(p)
    return f"    priv fn {snake(function)}({', '.join(joined)}){result(function, match[1], body)}" \
           f" = \"{symbol}\"\n"


def expand_macros(source):
    out = []
    for match in re.finditer(r"#define V\(NAME\)((?:[^\n]*\\\n)+[^\n]*\n)(.*?)#undef V", source, re.S):
        template = match[1].replace("\\\n", "\n")
        names = re.findall(r"V\((\w+)\)", match[2])
        if names == ["V"] or not names:
            names = TYPED_ARRAYS
        for name in names:
            out.append(re.sub(r"[ \t]+", " ", template.replace("##NAME##", name)
                              .replace("Get##NAME", f"Get{name}").replace("NAME", name)))
    return re.sub(r"\n ", "\n", "\n".join(out))


def main():
    args = [a for a in sys.argv[1:] if a != "--check"]
    if len(args) != 1:
        raise SystemExit(__doc__)
    binding = pathlib.Path(args[0]).read_text()
    binding += "\n" + expand_macros(binding)
    shim = (ROOT / "src/shim.c").read_text()
    out = HEADER
    functions = list(FREE)
    group = None
    for word in NAMES.split():
        if word.endswith(":"):
            group = word[:-1]
        else:
            functions.append(f"{group}__{word}")
    for function in functions:
        out += declaration(binding, f"v8__{function}", function)
    out += "\n"
    for symbol in re.findall(r"^\w[\w *]*?\b(bv8_\w+)\(", shim, re.M):
        out += declaration(shim, symbol, symbol)
    out += "}\n"
    target = ROOT / "src/sys.blood"
    if "--check" in sys.argv:
        if target.read_text() != out:
            raise SystemExit("src/sys.blood is out of date: run tools/gen-sys.py")
    else:
        target.write_text(out)


if __name__ == "__main__":
    main()
