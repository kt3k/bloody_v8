/* Memory that V8 and the program share without a copy. See src/raw_memory.blood. */
#include "shim.h"

typedef void (*BackingStoreDeleter)(void *address, size_t length, void *data);

BackingStore *v8__ArrayBuffer__NewBackingStore__with_data(void *, size_t, BackingStoreDeleter,
                                                          void *data);
BackingStore *v8__SharedArrayBuffer__NewBackingStore__with_data(void *, size_t, BackingStoreDeleter,
                                                                void *data);
void *v8__BackingStore__Data(const BackingStore *);
BackingStore *std__shared_ptr__v8__BackingStore__get(const SharedPtr *);
size_t v8__ArrayBufferView__ByteOffset(Handle);
void *v8__ArrayBufferView__Buffer__Data(Handle);
void *v8__ArrayBuffer__Data(Handle);
void *v8__SharedArrayBuffer__Data(Handle);
Handle v8__String__NewExternalOneByte(Isolate *, uint8_t *, size_t,
                                      void (*)(uint8_t *, size_t));
Handle v8__String__NewExternalTwoByte(Isolate *, uint16_t *, size_t,
                                      void (*)(uint16_t *, size_t));

typedef void (*RawDeleterCallback)(uint64_t address, uint64_t length, uint64_t data);

typedef struct {
  RawDeleterCallback deleter; /* Or NULL. */
  uint64_t data;
} Deleter;

static void run_deleter(void *address, size_t length, void *data) {
  Deleter *self = data;
  if (self->deleter) self->deleter((uintptr_t)address, length, self->data);
  free(self);
}

StoreRef *bv8_raw_backing_store(uint64_t address, size_t length, bool shared,
                                RawDeleterCallback deleter_or_null, uint64_t user_data) {
  bv8_initialize();
  Deleter *deleter = allocate(sizeof(Deleter));
  *deleter = (Deleter){deleter_or_null, user_data};
  return store_ref_from_unique(
      (shared ? v8__SharedArrayBuffer__NewBackingStore__with_data
              : v8__ArrayBuffer__NewBackingStore__with_data)((void *)(uintptr_t)address, length,
                                                             run_deleter, deleter));
}

uint64_t bv8_raw_backing_store_data(const StoreRef *store) {
  return (uintptr_t)v8__BackingStore__Data(std__shared_ptr__v8__BackingStore__get(store));
}

uint64_t bv8_raw_buffer_data(Handle buffer, bool shared) {
  return (uintptr_t)(shared ? v8__SharedArrayBuffer__Data(buffer) : v8__ArrayBuffer__Data(buffer));
}

/* The view must not be empty of a buffer: see `v8::ArrayBufferView::Buffer`. */
uint64_t bv8_raw_view_data(Handle view) {
  uint8_t *data = v8__ArrayBufferView__Buffer__Data(view);
  return data ? (uintptr_t)data + v8__ArrayBufferView__ByteOffset(view) : 0;
}

/* `view` is a `ValueView` of strings.c. */
uint64_t bv8_raw_value_view_data(const uint64_t *view) { return view[1]; }

Handle bv8_raw_string_one_byte(Isolate *isolate, uint64_t address, size_t length,
                               void (*destructor)(uint8_t *, size_t)) {
  return v8__String__NewExternalOneByte(isolate, (uint8_t *)(uintptr_t)address, length, destructor);
}

Handle bv8_raw_string_two_byte(Isolate *isolate, uint64_t address, size_t length,
                               void (*destructor)(uint16_t *, size_t)) {
  return v8__String__NewExternalTwoByte(isolate, (uint16_t *)(uintptr_t)address, length, destructor);
}

/* Only so that `CFunction.from_address` needs the capability. */
uint64_t bv8_raw_function_address(uint64_t address) { return address; }
