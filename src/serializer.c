/* The delegates of `v8::ValueSerializer` and `v8::ValueDeserializer`.
 *
 * V8 asks its embedder how to write shared memory, Wasm modules and host objects. Shared memory and
 * modules go through a `SharedTable`: the stream holds only an index. Host objects go to callbacks. */
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct Isolate Isolate;
typedef struct BackingStore BackingStore;
typedef struct CompiledWasmModule CompiledWasmModule;
typedef const void *Handle;
typedef struct {
  void *pointers[2];
} SharedPtr;
enum { JUST_FALSE, JUST_TRUE, NOTHING }; /* rusty_v8's `MaybeBool`. */

BackingStore *std__shared_ptr__v8__BackingStore__get(const SharedPtr *);
void std__shared_ptr__v8__BackingStore__reset(SharedPtr *);
SharedPtr v8__SharedArrayBuffer__GetBackingStore(Handle);
Handle v8__SharedArrayBuffer__New__with_backing_store(Isolate *, const SharedPtr *);
CompiledWasmModule *v8__WasmModuleObject__GetCompiledModule(Handle);
Handle v8__WasmModuleObject__FromCompiledModule(Isolate *, const CompiledWasmModule *);
void v8__CompiledWasmModule__DELETE(CompiledWasmModule *);
Handle v8__String__NewFromUtf8(Isolate *, const char *, int type, int length);
Handle v8__Exception__Error(Handle message);
Handle v8__Isolate__ThrowException(Isolate *, Handle exception);
void v8__ValueSerializer__Delegate__CONSTRUCT(void *);
void v8__ValueSerializer__CONSTRUCT(void *, Isolate *, void *delegate);
void v8__ValueSerializer__DESTRUCT(void *);
void v8__ValueSerializer__Release(void *, uint8_t **, size_t *);
void v8__ValueDeserializer__Delegate__CONSTRUCT(void *);
void v8__ValueDeserializer__CONSTRUCT(void *, Isolate *, const uint8_t *, size_t, void *delegate);
void v8__ValueDeserializer__DESTRUCT(void *);
bool v8__ValueDeserializer__ReadRawBytes(void *, size_t, const void **);

/* --- SharedTable -------------------------------------------------------------------------- */

/* Counts references, and locks, because its users can be on different threads. */
typedef struct {
  pthread_mutex_t lock;
  size_t references;
  SharedPtr *stores;
  size_t store_count;
  CompiledWasmModule **modules;
  size_t module_count;
} SharedTable;

SharedTable *bv8_shared_table_new(void) {
  SharedTable *self = calloc(1, sizeof(SharedTable));
  if (!self || pthread_mutex_init(&self->lock, NULL)) abort();
  self->references = 1;
  return self;
}

static SharedTable *table_retain(SharedTable *self) {
  if (!self) return NULL;
  pthread_mutex_lock(&self->lock);
  self->references++;
  pthread_mutex_unlock(&self->lock);
  return self;
}

void bv8_shared_table_release(SharedTable *self) {
  pthread_mutex_lock(&self->lock);
  size_t left = --self->references;
  pthread_mutex_unlock(&self->lock);
  if (left) return;
  for (size_t i = 0; i < self->store_count; i++)
    std__shared_ptr__v8__BackingStore__reset(&self->stores[i]);
  for (size_t i = 0; i < self->module_count; i++) v8__CompiledWasmModule__DELETE(self->modules[i]);
  free(self->stores);
  free(self->modules);
  pthread_mutex_destroy(&self->lock);
  free(self);
}

static void *grow(void *items, size_t count, size_t size) {
  /* `count` rises one at a time, so reallocate only at powers of two. */
  if (count & (count - 1)) return items;
  items = realloc(items, (count ? 2 * count : 1) * size);
  if (!items) abort();
  return items;
}

static uint32_t table_add_store(SharedTable *self, SharedPtr store) {
  BackingStore *target = std__shared_ptr__v8__BackingStore__get(&store);
  pthread_mutex_lock(&self->lock);
  size_t id = 0;
  while (id < self->store_count && std__shared_ptr__v8__BackingStore__get(&self->stores[id]) != target)
    id++;
  if (id < self->store_count) {
    std__shared_ptr__v8__BackingStore__reset(&store);
  } else {
    self->stores = grow(self->stores, id, sizeof(SharedPtr));
    self->stores[self->store_count++] = store;
  }
  pthread_mutex_unlock(&self->lock);
  return (uint32_t)id;
}

static uint32_t table_add_module(SharedTable *self, CompiledWasmModule *module) {
  pthread_mutex_lock(&self->lock);
  size_t id = self->module_count;
  self->modules = grow(self->modules, id, sizeof(CompiledWasmModule *));
  self->modules[self->module_count++] = module;
  pthread_mutex_unlock(&self->lock);
  return (uint32_t)id;
}

/* --- ValueSerializer ---------------------------------------------------------------------- */

typedef struct ValueSerializer ValueSerializer;
typedef struct ValueDeserializer ValueDeserializer;
typedef struct Serializer Serializer;
typedef struct Deserializer Deserializer;
typedef void (*DataCloneErrorCallback)(Handle message);
typedef int (*HostObjectCallback)(Serializer *self, Handle object, uint64_t data);
typedef Handle (*ReadHostObjectCallback)(Deserializer *self, uint64_t data);

struct Serializer {
  size_t delegate; /* First, so that V8's `this` is a `Serializer *`. */
  size_t serializer;
  Isolate *isolate;
  SharedTable *table; /* Or NULL. */
  DataCloneErrorCallback throw_error;
  HostObjectCallback is_host_object, write_host_object;
  uint64_t data;
};

static void throw_error(Isolate *isolate, const char *text) {
  Handle message = v8__String__NewFromUtf8(isolate, text, 0, (int)strlen(text));
  v8__Isolate__ThrowException(isolate, v8__Exception__Error(message));
}

Serializer *bv8_serializer_new(Isolate *isolate, SharedTable *table_or_null,
                                          DataCloneErrorCallback throw_or_null,
                                          HostObjectCallback is_host_object_or_null,
                                          HostObjectCallback write_host_object_or_null,
                                          uint64_t user_data) {
  Serializer *self = malloc(sizeof(Serializer));
  if (!self) abort();
  *self = (Serializer){0,
                            0,
                            isolate,
                            table_retain(table_or_null),
                            throw_or_null,
                            is_host_object_or_null,
                            write_host_object_or_null,
                            user_data};
  v8__ValueSerializer__Delegate__CONSTRUCT(&self->delegate);
  v8__ValueSerializer__CONSTRUCT(&self->serializer, isolate, &self->delegate);
  return self;
}

void bv8_serializer_delete(Serializer *self) {
  v8__ValueSerializer__DESTRUCT(&self->serializer);
  if (self->table) bv8_shared_table_release(self->table);
  free(self);
}

Isolate *bv8_serializer_isolate(const Serializer *self) { return self->isolate; }

/* What rusty_v8's functions take. */
ValueSerializer *bv8_serializer_inner(Serializer *self) { return (ValueSerializer *)&self->serializer; }

/* V8 wrote this many bytes since the last call. `bv8_serializer_take` must follow. */
size_t bv8_serializer_release(Serializer *self, uint64_t *buffer) {
  uint8_t *data;
  size_t size;
  v8__ValueSerializer__Release(&self->serializer, &data, &size);
  *buffer = (uintptr_t)data;
  return size;
}

void bv8_serializer_take(uint64_t buffer, uint8_t *out, size_t length) {
  uint8_t *data = (uint8_t *)(uintptr_t)buffer;
  if (length) memcpy(out, data, length);
  free(data);
}

void v8__ValueSerializer__Delegate__ThrowDataCloneError(Serializer *self, Handle message) {
  if (self->throw_error) self->throw_error(message);
  else v8__Isolate__ThrowException(self->isolate, v8__Exception__Error(message));
}

bool v8__ValueSerializer__Delegate__HasCustomHostObject(Serializer *self, Isolate *isolate) {
  (void)isolate;
  return self->is_host_object;
}

int v8__ValueSerializer__Delegate__IsHostObject(Serializer *self, Isolate *isolate, Handle object) {
  (void)isolate;
  return self->is_host_object ? self->is_host_object(self, object, self->data) : JUST_FALSE;
}

static void throw_clone_error(Serializer *self, const char *text) {
  v8__ValueSerializer__Delegate__ThrowDataCloneError(
      self, v8__String__NewFromUtf8(self->isolate, text, 0, (int)strlen(text)));
}

int v8__ValueSerializer__Delegate__WriteHostObject(Serializer *self, Isolate *isolate,
                                                   Handle object) {
  (void)isolate;
  if (self->write_host_object) return self->write_host_object(self, object, self->data);
  throw_clone_error(self, "Host object could not be cloned.");
  return NOTHING;
}

/* If this or the next one returns false without an exception, V8 leaves a hole in the stream. */
bool v8__ValueSerializer__Delegate__GetSharedArrayBufferId(Serializer *self, Isolate *isolate,
                                                           Handle buffer, uint32_t *result) {
  (void)isolate;
  if (!self->table) {
    throw_clone_error(self, "#<SharedArrayBuffer> could not be cloned.");
    return false;
  }
  *result = table_add_store(self->table, v8__SharedArrayBuffer__GetBackingStore(buffer));
  return true;
}

bool v8__ValueSerializer__Delegate__GetWasmModuleTransferId(Serializer *self, Isolate *isolate,
                                                            Handle module, uint32_t *result) {
  (void)isolate;
  if (!self->table) {
    throw_clone_error(self, "#<Module> could not be cloned.");
    return false;
  }
  *result = table_add_module(self->table, v8__WasmModuleObject__GetCompiledModule(module));
  return true;
}

void *v8__ValueSerializer__Delegate__ReallocateBufferMemory(Serializer *self, void *buffer,
                                                            size_t size, size_t *actual_size) {
  (void)self;
  *actual_size = size;
  return realloc(buffer, size);
}

void v8__ValueSerializer__Delegate__FreeBufferMemory(Serializer *self, void *buffer) {
  (void)self;
  free(buffer);
}

/* --- ValueDeserializer -------------------------------------------------------------------- */

struct Deserializer {
  size_t delegate; /* First, so that V8's `this` is a `Deserializer *`. */
  size_t deserializer;
  Isolate *isolate;
  SharedTable *table; /* Or NULL. */
  ReadHostObjectCallback read_host_object;
  uint64_t data;
  uint8_t *bytes;
};

Deserializer *bv8_deserializer_new(Isolate *isolate, const uint8_t *bytes, size_t length,
                                              SharedTable *table_or_null,
                                              ReadHostObjectCallback read_host_object_or_null,
                                              uint64_t user_data) {
  Deserializer *self = malloc(sizeof(Deserializer));
  uint8_t *copy = malloc(length ? length : 1);
  if (!self || !copy) abort();
  if (length) memcpy(copy, bytes, length);
  *self = (Deserializer){
      0, 0, isolate, table_retain(table_or_null), read_host_object_or_null, user_data, copy};
  v8__ValueDeserializer__Delegate__CONSTRUCT(&self->delegate);
  v8__ValueDeserializer__CONSTRUCT(&self->deserializer, isolate, copy, length, &self->delegate);
  return self;
}

void bv8_deserializer_delete(Deserializer *self) {
  v8__ValueDeserializer__DESTRUCT(&self->deserializer);
  if (self->table) bv8_shared_table_release(self->table);
  free(self->bytes);
  free(self);
}

Isolate *bv8_deserializer_isolate(const Deserializer *self) { return self->isolate; }

ValueDeserializer *bv8_deserializer_inner(Deserializer *self) {
  return (ValueDeserializer *)&self->deserializer;
}

bool bv8_deserializer_read_raw_bytes(Deserializer *self, uint8_t *out, size_t length) {
  const void *data;
  if (!v8__ValueDeserializer__ReadRawBytes(&self->deserializer, length, &data)) return false;
  if (length) memcpy(out, data, length);
  return true;
}

static const char *const READ_ERROR = "Unable to deserialize cloned data.";

Handle v8__ValueDeserializer__Delegate__ReadHostObject(Deserializer *self, Isolate *isolate) {
  if (self->read_host_object) return self->read_host_object(self, self->data);
  throw_error(isolate, READ_ERROR);
  return NULL;
}

Handle v8__ValueDeserializer__Delegate__GetSharedArrayBufferFromId(Deserializer *self,
                                                                   Isolate *isolate, uint32_t id) {
  Handle result = NULL;
  if (self->table) {
    pthread_mutex_lock(&self->table->lock);
    if (id < self->table->store_count)
      result = v8__SharedArrayBuffer__New__with_backing_store(isolate, &self->table->stores[id]);
    pthread_mutex_unlock(&self->table->lock);
  }
  if (!result) throw_error(isolate, READ_ERROR);
  return result;
}

Handle v8__ValueDeserializer__Delegate__GetWasmModuleFromId(Deserializer *self, Isolate *isolate,
                                                            uint32_t id) {
  Handle result = NULL;
  if (self->table) {
    pthread_mutex_lock(&self->table->lock);
    if (id < self->table->module_count)
      result = v8__WasmModuleObject__FromCompiledModule(isolate, self->table->modules[id]);
    pthread_mutex_unlock(&self->table->lock);
  }
  if (!result) throw_error(isolate, READ_ERROR);
  return result;
}
