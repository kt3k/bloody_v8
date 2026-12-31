/* Stubs for hooks that rusty_v8 implements in Rust. V8 calls them only for features that this
 * package does not expose yet. Replace a stub with a `@c_fn` when you add its feature. */
#include <stdio.h>
#include <stdlib.h>

#define STUB(name)                                                 \
  void name(void) {                                                \
    fprintf(stderr, "bloody-v8: unsupported V8 hook %s\n", #name); \
    abort();                                                       \
  }

STUB(crdtp__DomainDispatcher__BASE__Dispatch)
STUB(crdtp__DomainDispatcher__BASE__Drop)
STUB(crdtp__FallthroughCallback__Drop)
STUB(crdtp__FallthroughCallback__Run)
STUB(crdtp__FrontendChannel__BASE__flushProtocolNotifications)
STUB(crdtp__FrontendChannel__BASE__sendProtocolNotification)
STUB(crdtp__FrontendChannel__BASE__sendProtocolResponse)
STUB(rusty_v8_RustObj_drop)
STUB(rusty_v8_RustObj_get_name)
STUB(rusty_v8_RustObj_trace)
STUB(v8__Platform__CustomPlatform__BASE__DROP)
STUB(v8__Platform__CustomPlatform__BASE__OnAllocatePages)
STUB(v8__Platform__CustomPlatform__BASE__OnDecommitPages)
STUB(v8__Platform__CustomPlatform__BASE__OnFreePages)
STUB(v8__Platform__CustomPlatform__BASE__OnPagesAllocated)
STUB(v8__Platform__CustomPlatform__BASE__OnRecommitPages)
STUB(v8__Platform__CustomPlatform__BASE__OnReleasePages)
STUB(v8__Platform__CustomPlatform__BASE__OnSetPermissions)
STUB(v8__Platform__CustomPlatform__BASE__PostDelayedTask)
STUB(v8__Platform__CustomPlatform__BASE__PostIdleTask)
STUB(v8__Platform__CustomPlatform__BASE__PostNonNestableDelayedTask)
STUB(v8__Platform__CustomPlatform__BASE__PostNonNestableTask)
STUB(v8__Platform__CustomPlatform__BASE__PostTask)
STUB(v8__ValueDeserializer__Delegate__GetSharedArrayBufferFromId)
STUB(v8__ValueDeserializer__Delegate__GetWasmModuleFromId)
STUB(v8__ValueDeserializer__Delegate__ReadHostObject)
STUB(v8__ValueSerializer__Delegate__FreeBufferMemory)
STUB(v8__ValueSerializer__Delegate__GetSharedArrayBufferId)
STUB(v8__ValueSerializer__Delegate__GetWasmModuleTransferId)
STUB(v8__ValueSerializer__Delegate__HasCustomHostObject)
STUB(v8__ValueSerializer__Delegate__IsHostObject)
STUB(v8__ValueSerializer__Delegate__ReallocateBufferMemory)
STUB(v8__ValueSerializer__Delegate__ThrowDataCloneError)
STUB(v8__ValueSerializer__Delegate__WriteHostObject)
STUB(v8_inspector__V8InspectorClient__BASE__consoleAPIMessage)
STUB(v8_inspector__V8InspectorClient__BASE__descriptionForValueSubtype)
STUB(v8_inspector__V8InspectorClient__BASE__ensureDefaultContextInGroup)
STUB(v8_inspector__V8InspectorClient__BASE__generateUniqueId)
STUB(v8_inspector__V8InspectorClient__BASE__quitMessageLoopOnPause)
STUB(v8_inspector__V8InspectorClient__BASE__resourceNameToUrl)
STUB(v8_inspector__V8InspectorClient__BASE__runIfWaitingForDebugger)
STUB(v8_inspector__V8InspectorClient__BASE__runMessageLoopOnPause)
STUB(v8_inspector__V8InspectorClient__BASE__valueSubtype)
STUB(v8_inspector__V8InspectorSession__Inspectable__BASE__DROP)
STUB(v8_inspector__V8InspectorSession__Inspectable__BASE__get)
STUB(v8_inspector__V8Inspector__Channel__BASE__flushProtocolNotifications)
STUB(v8_inspector__V8Inspector__Channel__BASE__sendNotification)
STUB(v8_inspector__V8Inspector__Channel__BASE__sendResponse)
