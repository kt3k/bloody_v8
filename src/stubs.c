/* Stubs for hooks that rusty_v8 implements in Rust. V8 calls them only for features that this
 * package does not expose yet. Replace a stub with a `@c_fn` when you add its feature. */
#include <stdio.h>
#include <stdlib.h>

#define STUB(name)                                                 \
  void name(void) {                                                \
    fprintf(stderr, "bloody_v8: unsupported V8 hook %s\n", #name); \
    abort();                                                       \
  }

STUB(crdtp__DomainDispatcher__BASE__Dispatch)
STUB(crdtp__DomainDispatcher__BASE__Drop)
STUB(crdtp__FallthroughCallback__Drop)
STUB(crdtp__FallthroughCallback__Run)
STUB(crdtp__FrontendChannel__BASE__flushProtocolNotifications)
STUB(crdtp__FrontendChannel__BASE__sendProtocolNotification)
STUB(crdtp__FrontendChannel__BASE__sendProtocolResponse)
