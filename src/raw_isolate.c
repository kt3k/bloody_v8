/* Entering an isolate by its address. See src/raw_isolate.blood. */
#include <stdint.h>
#include <stdlib.h>

#include "shim.h"

void v8__Isolate__Enter(Isolate *);

Isolate *bv8_raw_isolate_enter(uint64_t address) {
  Isolate *isolate = (Isolate *)(uintptr_t)address;
  if (!isolate) abort();
  v8__Isolate__Enter(isolate);
  return isolate;
}
