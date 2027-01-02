#!/usr/bin/env python3
"""Writes src/sys.blood from rusty_v8's src/binding.cc and our C files.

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
  RequestGarbageCollectionForTesting ClearKeptObjects HasPendingBackgroundTasks
  SetAllowWasmCodeGenerationCallback SetHostImportModuleWithPhaseDynamicallyCallback
  SetWasmAsyncResolvePromiseCallback GetCurrentHostDefinedOptions GetDataFromSnapshotOnce SetPromiseHook SetPrepareStackTraceCallback
  SetHostInitializeImportMetaObjectCallback SetHostImportModuleDynamicallyCallback
  GetHeapStatistics NumberOfHeapSpaces AdjustAmountOfExternalAllocatedMemory SetIdle
  DateTimeConfigurationChangeNotification AddMessageListener SetCaptureStackTraceForUncaughtExceptions SetWasmStreamingCallback
HandleScope: CONSTRUCT DESTRUCT
Local: New
Global: New
Data: EQ IsBigInt IsBoolean IsContext IsFixedArray IsFunctionTemplate IsModule IsModuleRequest IsName
  IsNumber IsObjectTemplate IsPrimitive IsPrivate IsString IsSymbol IsValue
Value: IsUndefined IsNull IsNullOrUndefined IsTrue IsFalse IsSymbol IsFunction IsArray IsObject
  IsBigInt IsBoolean IsNumber IsString IsInt32 IsUint32 IsDate IsNumberObject IsBigIntObject IsBooleanObject
  IsStringObject IsSymbolObject IsName IsNativeError IsRegExp
  IsAsyncFunction IsGeneratorFunction IsPromise IsMap IsSet IsWeakMap IsWeakSet IsWeakRef IsWasmNull
  IsExternal IsArrayBuffer IsSharedArrayBuffer IsArrayBufferView IsTypedArray IsDataView IsProxy
  IsUint8Array IsUint8ClampedArray IsInt8Array IsUint16Array IsInt16Array IsUint32Array IsInt32Array
  IsFloat16Array IsFloat32Array IsFloat64Array IsBigUint64Array IsBigInt64Array
  IsModuleNamespaceObject IsWasmModuleObject IsWasmMemoryObject IsArgumentsObject IsMapIterator
  IsSetIterator IsGeneratorObject StrictEquals SameValue ToString ToDetailString ToNumber ToInteger ToObject ToBigInt ToBoolean
  InstanceOf NumberValue IntegerValue Uint32Value Int32Value BooleanValue TypeOf GetHash
Boolean: New Value
FixedArray: Length Get
PrimitiveArray: New Length Set Get
String: Empty Concat Length Utf8Length WriteUtf8_v2 IsExternal IsOneByte ContainsOnlyOneByte
  StringEquals InternalizeString IsExternalOneByte IsExternalTwoByte
Name: GetIdentityHash
Symbol: New For ForApi Description GetAsyncIterator GetHasInstance GetIsConcatSpreadable GetIterator
  GetMatch GetReplace GetSearch GetSplit GetToPrimitive GetToStringTag GetUnscopables GetDispose
  GetAsyncDispose
Private: New ForApi Name
Number: New Value
Integer: New NewFromUnsigned Value
BigInt: New NewFromUnsigned NewFromWords Uint64Value Int64Value WordCount ToWordsArray
Template: Set SetIntrinsicDataProperty SetNativeDataProperty SetLazyDataProperty
ObjectTemplate: New NewInstance InternalFieldCount SetInternalFieldCount SetImmutableProto
  SetAccessorProperty SetNamedPropertyHandler SetIndexedPropertyHandler SetCallAsFunctionHandler
FunctionTemplate: New GetFunction SetClassName Inherit ReadOnlyPrototype RemovePrototype HasInstance
  PrototypeTemplate InstanceTemplate SetAccessorProperty
Signature: New
Object: New New__with_prototype_and_properties Get GetIndex GetPrototype Set SetIndex SetPrototype
  CreateDataProperty DefineOwnProperty GetIdentityHash GetCreationContext GetConstructorName
  GetOwnPropertyNames GetPropertyNames Has HasIndex HasOwnProperty Delete DeleteIndex
  InternalFieldCount GetInternalField SetInternalField IsApiWrapper SetIntegrityLevel GetPrivate SetPrivate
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
Context: GetNumberOfEmbedderDataFields FromSnapshot GetDataFromSnapshotOnce GetEmbedderData SetEmbedderData Enter Exit Global GetSecurityToken SetSecurityToken UseDefaultSecurityToken
  GetExtrasBindingObject SetPromiseHooks AllowCodeGenerationFromStrings DetachGlobal
  SetContinuationPreservedEmbedderData GetContinuationPreservedEmbedderData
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
  GetEndPosition GetStartColumn GetEndColumn GetWasmFunctionIndex ErrorLevel IsSharedCrossOrigin
  IsOpaque
StackTrace: CurrentStackTrace GetFrameCount GetFrame
StackFrame: GetLineNumber GetColumn GetScriptId GetScriptName GetFunctionName IsEval IsConstructor
  GetScriptNameOrSourceURL GetScriptSource GetScriptSourceMappingURL IsWasm IsUserJavaScript
Script: GetUnboundScript ScriptId Run
UnboundScript: BindToCurrentContext ScriptId GetSourceMappingURL GetSourceURL
UnboundModuleScript: GetSourceMappingURL GetSourceURL
Module: GetStatus GetException GetModuleRequests SourceOffsetToLocation GetModuleNamespace GetModuleNamespace2 EvaluateForImportDefer
  GetIdentityHash ScriptId Evaluate IsGraphAsync IsSourceTextModule IsSyntheticModule
  CreateSyntheticModule SetSyntheticModuleExport HasTopLevelAwait GetUnboundModuleScript
ScriptCompiler: CachedDataVersionTag
ModuleRequest: GetSpecifier GetPhase GetSourceOffset GetImportAttributes
ArrayBuffer: New__with_byte_length ByteLength Detach IsDetachable WasDetached MaybeNew
  IsResizableByUserJavaScript IsImmutable SetDetachKey
SharedArrayBuffer: New__with_byte_length ByteLength
DataView: New New__with_shared_buffer
TypedArray: Length
ArrayBufferView: HasBuffer Buffer ByteLength ByteOffset CopyContents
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
ValueSerializer: SetTreatArrayBufferViewsAsHostObjects WriteHeader WriteValue TransferArrayBuffer
  WriteUint32 WriteUint64 WriteDouble WriteRawBytes
ValueDeserializer: ReadHeader ReadValue TransferArrayBuffer TransferSharedArrayBuffer
  SetSupportsLegacyWireFormat ReadUint32 ReadUint64 ReadDouble GetWireFormatVersion
WasmModuleObject: FromCompiledModule Compile
WasmMemoryObject: Buffer
WasmModuleCompilation: OnBytesReceived Abort DELETE
"""
# The expansion of `EACH_TYPED_ARRAY` in rusty_v8's src/binding.hpp.
TYPED_ARRAYS = [
    "Uint8Array", "Uint8ClampedArray", "Int8Array", "Uint16Array", "Int16Array", "Uint32Array",
    "Int32Array", "Float16Array", "Float32Array", "Float64Array", "BigUint64Array", "BigInt64Array",
]
FREE = ["Null", "Undefined"]
C_FILES = ["shim.c", "serializer.c", "fast_api.c", "cppgc.c", "heap.c", "inspector.c", "strings.c", "platform.c", "context.c"]

# Pointer parameters that may be NULL, besides those named `*_or_null`.
NULLABLE = {
    ("Context__SetPromiseHooks", "init_hook"), ("Context__SetPromiseHooks", "before_hook"),
    ("Context__SetPromiseHooks", "after_hook"), ("Context__SetPromiseHooks", "resolve_hook"),
    ("ObjectTemplate__New", "templ"),
    ("FunctionTemplate__New", "c_functions"), ("Symbol__New", "description"),
    ("Private__New", "name"), ("Private__ForApi", "name"), ("ArrayBuffer__Detach", "key"),
    ("String__WriteUtf8_v2", "processed_characters_return"),
    ("Template__SetNativeDataProperty", "setter"), ("Object__SetAccessor", "setter"),
    ("ObjectTemplate__SetAccessorProperty", "getter"), ("ObjectTemplate__SetAccessorProperty", "setter"),
    ("FunctionTemplate__SetAccessorProperty", "getter"),
    ("FunctionTemplate__SetAccessorProperty", "setter"),
    ("Context__FromSnapshot", "global_object"), ("Context__FromSnapshot", "microtask_queue"),
}
for _kind in ("Named", "Indexed"):
    for _name in ("getter", "setter", "query", "deleter", "enumerator", "definer", "descriptor"):
        NULLABLE.add((f"ObjectTemplate__Set{_kind}PropertyHandler", _name))
# Calls that return NULL although the C++ definition does not convert a `MaybeLocal`.
NULL_RESULTS = {
    "TryCatch__Exception", "TryCatch__Message", "TryCatch__ReThrow", "Exception__GetStackTrace",
    "StackFrame__GetScriptName", "StackFrame__GetFunctionName", "Message__GetStackTrace", "ArrayBufferView__Buffer",
    "Object__PreviewEntries", "String__Concat", "bv8_compile", "bv8_string_new",
    "StackFrame__GetScriptNameOrSourceURL", "StackFrame__GetScriptSource",
    "StackFrame__GetScriptSourceMappingURL", "bv8_weak_get", "bv8_create_code_cache",
    "bv8_isolate_create_blob", "bv8_property_descriptor_value", "bv8_property_descriptor_get",
    "bv8_property_descriptor_set",
    "StackTrace__CurrentStackTrace", "bv8_backing_store_new",
    "bv8_gc_upgrade", "bv8_gc_get_reference", "bv8_gc_get_member", "bv8_gc_get_weak_member",
    "bv8_string_new_from_utf8", "bv8_string_new_from_one_byte", "bv8_string_new_from_two_byte", "bv8_const_string_get",
    "bv8_string_new_external_one_byte", "bv8_string_new_external_two_byte",
    "bv8_set_flags_from_command_line",
    "bv8_gc_unwrap", "bv8_session_wrap_object", "bv8_convert_protocol_message",
}
SCALARS = {
    "bool": "bool", "int": "i32", "int32_t": "i32", "uint32_t": "u32", "int64_t": "i64",
    "uint64_t": "u64", "size_t": "u64", "double": "f64", "MaybeBool": "i32",
}
ENUMS = {
    "MicrotasksPolicy", "KeyCollectionMode", "PropertyFilter", "IndexFilter", "KeyConversionMode",
    "PropertyAttribute", "IntegrityLevel", "ConstructorBehavior", "SideEffectType",
    "RegExp::Flags", "Promise::PromiseState", "Module::Status", "ModuleImportPhase",
    "Isolate::GarbageCollectionType", "PropertyHandlerFlags", "Intrinsic", "BackingStoreInitializationMode",
    "Isolate::TimeZoneDetection",
}
STRUCTS = {
    "ExecutionScope": "ExecutionScopeBuffer", "ValueView": "ValueViewBuffer",
    "HandleScope": "HandleScopeBuffer", "HeapStatistics": "HeapStatistics", "ReturnValue<Value>": "ReturnSlot", "Location": "Location",
    "Maybe<bool>": "MaybeBool", "Maybe<double>": "MaybeF64", "Maybe<int64_t>": "MaybeI64",
    "Maybe<uint32_t>": "MaybeU32", "Maybe<int32_t>": "MaybeI32",
    "Maybe<PropertyAttribute>": "MaybeI32",
}
HANDLES = {
    "Isolate": "IsolatePtr", "TryCatch": "TryCatchPtr",
    "FunctionCallbackInfo<Value>": "FunctionCallbackInfo", "Annex": "AnnexPtr",
    "PropertyCallbackInfo<Value>": "PropertyCallbackInfo", "StoreRef": "BackingStorePtr",
    "Bytes": "BytesPtr", "Weak": "WeakPtr", "PropertyDescriptor": "PropertyDescriptorPtr",
    "WasmStream": "WasmStreamPtr", "CompiledWasmModule": "CompiledWasmModulePtr",
    "WasmModuleCompilation": "WasmModuleCompilationPtr", "SharedTable": "SharedTablePtr",
    "Serializer": "SerializerPtr", "Deserializer": "DeserializerPtr",
    "QueueRoot": "QueueRootPtr", "Platform": "PlatformPtr", "Task": "TaskPtr",
    "Inspector": "InspectorPtr", "Session": "SessionPtr", "Remote": "RemotePtr", "Persistent": "PersistentPtr", "WeakPersistent": "WeakPersistentPtr",
    "FastOneByteString": "FastOneByteString", "FastApiCallbackOptions": "FastApiCallbackOptions",
    "ValueSerializer": "ValueSerializerPtr", "ValueDeserializer": "ValueDeserializerPtr",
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
    "PromiseRejectCallback": "std.ffi.CFn<fn(v8.Raw, i32, Option<v8.Raw>) -> ()>",
    "PromiseHook": "std.ffi.CFn<fn(i32, v8.Raw, v8.Raw) -> ()>",
    "PrepareStackTraceCallback": "std.ffi.CFn<fn(v8.Raw, v8.Raw, v8.Raw) -> Option<v8.Raw>>",
    "HostInitializeImportMetaObjectCallback": "std.ffi.CFn<fn(v8.Raw, v8.Raw, v8.Raw) -> ()>",
    "HostImportModuleDynamicallyCallback":
        "std.ffi.CFn<fn(v8.Raw, v8.Raw, v8.Raw, v8.Raw, v8.Raw) -> Option<v8.Raw>>",
    "HostImportModuleWithPhaseDynamicallyCallback":
        "std.ffi.CFn<fn(v8.Raw, v8.Raw, v8.Raw, v8.Raw, i32, v8.Raw) -> Option<v8.Raw>>",
    "AllowWasmCodeGenerationCallback": "std.ffi.CFn<fn(v8.Raw, v8.Raw) -> bool>",
    "WasmAsyncResolvePromiseCallback":
        "std.ffi.CFn<fn(v8.IsolatePtr, v8.Raw, v8.Raw, v8.Raw, i32) -> ()>",
    "MessageCallback": "std.ffi.CFn<fn(v8.Raw, v8.Raw) -> ()>",
    "WasmStreamingCallback": "std.ffi.CFn<fn(v8.FunctionCallbackInfo) -> ()>",
    "WasmResolutionCallback": "std.ffi.CFn<fn(u64, Option<v8.Raw>, Option<v8.Raw>) -> ()>",
    "HeapChunkCallback": "std.ffi.CFn<fn(u64, [u8]) -> bool>",
    "NearHeapLimitCallback": "std.ffi.CFn<fn(u64, u64, u64) -> u64>",
    "GCCallback": "std.ffi.CFn<fn(v8.IsolatePtr, i32, i32, u64) -> ()>",
    "InterruptCallback": "std.ffi.CFn<fn(v8.IsolatePtr, u64) -> ()>",
    "FatalErrorCallback": "std.ffi.CFn<fn([u8], i32, [u8]) -> ()>",
    "PostTaskCallback": "std.ffi.CFn<fn(u64, v8.IsolateId, move v8.Task) -> ()>",
    "PostDelayedTaskCallback": "std.ffi.CFn<fn(u64, v8.IsolateId, move v8.Task, f64) -> ()>",
    "AllocatePagesCallback": "std.ffi.CFn<fn(u64, u64, u64, v8.PagePermission) -> bool>",
    "PagesAllocatedCallback": "std.ffi.CFn<fn(u64, u64, u64, v8.PagePermission) -> ()>",
    "FreePagesCallback": "std.ffi.CFn<fn(u64, u64, u64) -> ()>",
    "ReleasePagesCallback": "std.ffi.CFn<fn(u64, u64, u64, u64) -> ()>",
    "SetPermissionsCallback": "std.ffi.CFn<fn(u64, u64, u64, v8.PagePermission) -> bool>",
    "GroupCallback": "std.ffi.CFn<fn(u64, i32) -> ()>",
    "UniqueIdCallback": "std.ffi.CFn<fn(u64) -> i64>",
    "ConsoleCallback": "std.ffi.CFn<fn(u64, i32, i32, [u8], [u8], u32, u32) -> ()>",
    "ValueTextCallback": "std.ffi.CFn<fn(u64, v8.Raw, v8.Raw) -> Option<v8.Raw>>",
    "DefaultContextCallback": "std.ffi.CFn<fn(u64, i32) -> Option<v8.Raw>>",
    "ResourceUrlCallback": "std.ffi.CFn<fn(u64, [u8]) -> Option<v8.Raw>>",
    "ResponseCallback": "std.ffi.CFn<fn(u64, i32, [u8]) -> ()>",
    "NotificationCallback": "std.ffi.CFn<fn(u64, [u8]) -> ()>",
    "InspectableCallback": "std.ffi.CFn<fn(u64, v8.Raw) -> Option<v8.Raw>>",
    "FinalizerCallback": "std.ffi.CFn<fn(v8.IsolatePtr, u64) -> ()>",
    "GuaranteedFinalizerCallback": "std.ffi.CFn<fn(u64) -> ()>",
    "DataCloneErrorCallback": "std.ffi.CFn<fn(v8.Raw) -> ()>",
    "HostObjectCallback": "std.ffi.CFn<fn(v8.SerializerPtr, v8.Raw, u64) -> i32>",
    "ReadHostObjectCallback": "std.ffi.CFn<fn(v8.DeserializerPtr, u64) -> Option<v8.Raw>>",
}
# A property handler is for names or for indexes: `K` is the type of its first parameter.
for _kind, _key in (("Named", "v8.Raw"), ("Indexed", "u32")):
    for _name, _parameters, _result in (
            ("Getter", "K, v8.PropertyCallbackInfo", "v8.Intercepted"),
            ("Query", "K, v8.PropertyCallbackInfo", "v8.Intercepted"),
            ("Deleter", "K, v8.PropertyCallbackInfo", "v8.Intercepted"),
            ("Descriptor", "K, v8.PropertyCallbackInfo", "v8.Intercepted"),
            ("Setter", "K, v8.Raw, v8.PropertyCallbackInfo", "v8.Intercepted"),
            ("Definer", "K, v8.PropertyDescriptorPtr, v8.PropertyCallbackInfo", "v8.Intercepted"),
            ("Enumerator", "v8.PropertyCallbackInfo", "()")):
        for _version in ("", "V2"):
            CALLBACKS[f"{_kind}Property{_name}Callback{_version}"] = \
                f"std.ffi.CFn<fn({_parameters.replace('K', _key)}) -> {_result}>"
RESERVED = {"self", "type", "name", "data", "key", "value"}

HEADER = '''/// Declarations of rusty_v8's C ABI. Generated by tools/gen-sys.py; do not edit.
namespace v8

/// The C ABI of V8 and of our C files. Provide it at the root of a program: `provide { v8.Sys }`.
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
    if base in ("uint64_t", "uint16_t", "uint8_t", "char", "void") and pointer:
        element = {"uint64_t": "u64", "uint16_t": "u16"}.get(base, "u8")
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
        return f"{'' if const else 'mut '}{label}: {STRUCTS[base]}", None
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
                r"((\w+_)?length|capacity|elements_len|export_names_len): u64", p):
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
    shim = "\n".join((ROOT / "src" / f).read_text() for f in C_FILES)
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
