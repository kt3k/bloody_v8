/* Adapters for the parts of rusty_v8's C ABI that Blood cannot call directly: objects that need a
 * stable address, structs whose size Blood should not know, and raw memory access. */
#include <limits.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct Isolate Isolate;
typedef struct Platform Platform;
typedef struct TryCatch TryCatch;
/* Any `v8::Local<T>`, as the pointer that rusty_v8 passes. */
typedef const void *Handle;

const char *v8__V8__GetVersion(void);
void v8__V8__SetFlagsFromString(const char *flags, size_t length);
Platform *v8__Platform__NewUnprotectedDefaultPlatform(int threads, bool idle_tasks);
bool v8__Platform__PumpMessageLoop(Platform *, Isolate *, bool wait);
void v8__Platform__NotifyIsolateShutdown(Platform *, Isolate *);
void v8__V8__InitializePlatform(Platform *);
void v8__V8__Initialize(void);
void *v8__ArrayBuffer__Allocator__NewDefaultAllocator(void);
size_t v8__Isolate__CreateParams__SIZEOF(void);
void v8__Isolate__CreateParams__CONSTRUCT(void *);
void v8__ResourceConstraints__ConfigureDefaultsFromHeapSize(void *, size_t initial, size_t max);
Isolate *v8__Isolate__New(const void *params);
void v8__Isolate__Dispose(Isolate *);
uint32_t v8__Isolate__GetNumberOfDataSlots(Isolate *);
void *v8__Isolate__GetData(Isolate *, uint32_t slot);
void v8__Isolate__SetData(Isolate *, uint32_t slot, void *);
void v8__TryCatch__CONSTRUCT(TryCatch *, Isolate *);
void v8__TryCatch__DESTRUCT(TryCatch *);
Handle v8__Global__New(Isolate *, Handle);
void v8__Global__Reset(Handle);
void v8__ScriptOrigin__CONSTRUCT(void *, Handle name, int line, int column, bool shared, int id,
                                 Handle source_map, bool opaque, bool wasm, bool module, Handle);
void v8__ScriptCompiler__Source__CONSTRUCT(void *, Handle source, const void *origin, void *cache);
void v8__ScriptCompiler__Source__DESTRUCT(void *);
Handle v8__Script__Compile(Handle context, Handle source, const void *origin);
Handle v8__ScriptCompiler__Compile(Handle context, void *source, int options, int no_cache);
Handle v8__ScriptCompiler__CompileModule(Isolate *, void *source, int options, int no_cache);
void *v8__ArrayBuffer__Data(Handle);
size_t v8__ArrayBuffer__ByteLength(Handle);

/* A `std::shared_ptr`. Its reference count is atomic. */
typedef struct {
  void *pointers[2];
} SharedPtr;
typedef struct BackingStore BackingStore;

SharedPtr std__shared_ptr__v8__ArrayBuffer__Allocator__CONVERT__std__unique_ptr(void *);
void std__shared_ptr__v8__ArrayBuffer__Allocator__reset(SharedPtr *);
SharedPtr std__shared_ptr__v8__BackingStore__CONVERT__std__unique_ptr(BackingStore *);
SharedPtr std__shared_ptr__v8__BackingStore__COPY(const SharedPtr *);
BackingStore *std__shared_ptr__v8__BackingStore__get(const SharedPtr *);
void std__shared_ptr__v8__BackingStore__reset(SharedPtr *);
long std__shared_ptr__v8__BackingStore__use_count(const SharedPtr *);
typedef void (*BackingStoreDeleter)(void *data, size_t length, void *deleter_data);
BackingStore *v8__ArrayBuffer__NewBackingStore__with_mode(Isolate *, size_t, int init, int on_failure);
BackingStore *v8__SharedArrayBuffer__NewBackingStore__with_mode(Isolate *, size_t, int init,
                                                                int on_failure);
BackingStore *v8__ArrayBuffer__NewBackingStore__with_data(void *, size_t, BackingStoreDeleter, void *);
BackingStore *v8__SharedArrayBuffer__NewBackingStore__with_data(void *, size_t, BackingStoreDeleter,
                                                                void *);
BackingStore *v8__ArrayBuffer__NewResizableBackingStore(size_t length, size_t max_length);
SharedPtr v8__ArrayBuffer__GetBackingStore(Handle);
SharedPtr v8__SharedArrayBuffer__GetBackingStore(Handle);
Handle v8__ArrayBuffer__New__with_backing_store(Isolate *, const SharedPtr *);
Handle v8__SharedArrayBuffer__New__with_backing_store(Isolate *, const SharedPtr *);
void *v8__BackingStore__Data(const BackingStore *);
size_t v8__BackingStore__ByteLength(const BackingStore *);
size_t v8__BackingStore__MaxByteLength(const BackingStore *);
bool v8__BackingStore__IsShared(const BackingStore *);
bool v8__BackingStore__IsResizableByUserJavaScript(const BackingStore *);

/* --- Process ------------------------------------------------------------------------------ */

static pthread_once_t init_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t init_lock = PTHREAD_MUTEX_INITIALIZER;
static bool initialized;
static Platform *platform;

static void initialize(void) {
  pthread_mutex_lock(&init_lock);
  /* Unprotected: Blood threads that create isolates need not descend from this one. */
  platform = v8__Platform__NewUnprotectedDefaultPlatform(0, false);
  v8__V8__InitializePlatform(platform);
  v8__V8__Initialize();
  initialized = true;
  pthread_mutex_unlock(&init_lock);
}

void bv8_initialize(void) { pthread_once(&init_once, initialize); }

/* Returns false once V8 is initialized, because V8 freezes its flags then. */
bool bv8_set_flags(const char *flags, size_t length) {
  pthread_mutex_lock(&init_lock);
  bool ok = !initialized;
  if (ok) v8__V8__SetFlagsFromString(flags, length);
  pthread_mutex_unlock(&init_lock);
  return ok;
}

size_t bv8_version(char *out, size_t capacity) {
  const char *version = v8__V8__GetVersion();
  size_t length = strlen(version);
  if (length > capacity) length = capacity;
  memcpy(out, version, length);
  return length;
}

/* --- Isolate ------------------------------------------------------------------------------ */

/* Outlives its isolate for as long as a Global refers to it, so that releasing a Global after the
 * isolate is gone is harmless. An isolate and its globals stay on one thread. */
typedef struct {
  Isolate *isolate; /* NULL once disposed. */
  size_t globals;
} Annex;

/* `v8::Isolate::CreateParams`, as in rusty_v8's `isolate_create_params.rs`. */
typedef struct {
  void *code_event_handler;
  uint64_t constraints[7];
  void *snapshot_blob;
  void *counter_lookup;
  void *create_histogram;
  void *add_histogram_sample;
  void *array_buffer_allocator;
  SharedPtr array_buffer_allocator_shared;
  void *external_references;
  bool allow_atomics_wait;
  void *fatal_error_handler;
  void *oom_error_handler;
  void *cpp_heap;
} CreateParams;

static Annex *annex_of(Isolate *isolate) { return v8__Isolate__GetData(isolate, 0); }

Isolate *bv8_isolate_new(size_t initial_heap, size_t max_heap) {
  bv8_initialize();
  Annex *annex = calloc(1, sizeof(Annex));
  if (!annex || v8__Isolate__CreateParams__SIZEOF() != sizeof(CreateParams)) abort();
  CreateParams params;
  v8__Isolate__CreateParams__CONSTRUCT(&params);
  if (max_heap > 0) {
    v8__ResourceConstraints__ConfigureDefaultsFromHeapSize(params.constraints, initial_heap,
                                                          max_heap);
  }
  /* Shared, because a backing store can outlive the isolate and needs the allocator to free itself. */
  params.array_buffer_allocator_shared =
      std__shared_ptr__v8__ArrayBuffer__Allocator__CONVERT__std__unique_ptr(
          v8__ArrayBuffer__Allocator__NewDefaultAllocator());
  Isolate *isolate = v8__Isolate__New(&params);
  std__shared_ptr__v8__ArrayBuffer__Allocator__reset(&params.array_buffer_allocator_shared);
  annex->isolate = isolate;
  v8__Isolate__SetData(isolate, 0, annex);
  return isolate;
}

Isolate *v8__Isolate__GetCurrent(void);

Isolate *bv8_isolate_current(void) { return v8__Isolate__GetCurrent(); }

void bv8_isolate_dispose(Isolate *isolate) {
  Annex *annex = annex_of(isolate);
  v8__Platform__NotifyIsolateShutdown(platform, isolate);
  v8__Isolate__Dispose(isolate);
  annex->isolate = NULL;
  if (annex->globals == 0) free(annex);
}

bool bv8_pump_message_loop(Isolate *isolate) {
  return v8__Platform__PumpMessageLoop(platform, isolate, false);
}

/* --- Global ------------------------------------------------------------------------------- */

Annex *bv8_global_retain(Isolate *isolate) {
  Annex *annex = annex_of(isolate);
  annex->globals++;
  return annex;
}

bool bv8_global_belongs_to(Annex *annex, Isolate *isolate) { return annex->isolate == isolate; }

void bv8_global_release(Annex *annex, Handle handle) {
  if (annex->isolate) v8__Global__Reset(handle);
  if (--annex->globals == 0 && !annex->isolate) free(annex);
}

/* --- Escaping handles --------------------------------------------------------------------- */

Handle v8__Undefined(Isolate *);
Handle v8__Local__New(Isolate *, Handle);

/* Reserves a handle in the scope that is open now; `bv8_escape` fills it from an inner scope. This
 * is what `v8::EscapableHandleScope` does. */
Handle bv8_escape_slot(Isolate *isolate) { return v8__Local__New(isolate, v8__Undefined(isolate)); }

void bv8_escape(Handle slot, Handle handle) { *(uintptr_t *)slot = *(const uintptr_t *)handle; }

/* --- TryCatch ----------------------------------------------------------------------------- */

/* V8 links live TryCatch objects by address, so they cannot be Blood values, which may move. */
TryCatch *bv8_try_catch_new(Isolate *isolate) {
  TryCatch *self = malloc(6 * sizeof(size_t)); /* Asserted in rusty_v8's binding.cc. */
  if (!self) abort();
  v8__TryCatch__CONSTRUCT(self, isolate);
  return self;
}

void bv8_try_catch_delete(TryCatch *self) {
  v8__TryCatch__DESTRUCT(self);
  free(self);
}

/* --- Scripts ------------------------------------------------------------------------------ */

/* Larger than `v8::ScriptOrigin` and `v8::ScriptCompiler::Source`. */
typedef struct {
  _Alignas(16) char bytes[256];
} Opaque;

Handle bv8_script_compile(Handle context, Handle source, Handle name_or_null, int line,
                          int column) {
  if (!name_or_null) {
    Opaque buffer;
    v8__ScriptCompiler__Source__CONSTRUCT(&buffer, source, NULL, NULL);
    Handle script = v8__ScriptCompiler__Compile(context, &buffer, 0, 0);
    v8__ScriptCompiler__Source__DESTRUCT(&buffer);
    return script;
  }
  Opaque origin;
  v8__ScriptOrigin__CONSTRUCT(&origin, name_or_null, line, column, false, -1, NULL, false, false, false,
                              NULL);
  return v8__Script__Compile(context, source, &origin);
}

Handle bv8_module_compile(Isolate *isolate, Handle source, Handle name, int line, int column) {
  Opaque origin, buffer;
  v8__ScriptOrigin__CONSTRUCT(&origin, name, line, column, false, -1, NULL, false, false, true,
                              NULL);
  v8__ScriptCompiler__Source__CONSTRUCT(&buffer, source, &origin, NULL);
  Handle module = v8__ScriptCompiler__CompileModule(isolate, &buffer, 0, 0);
  v8__ScriptCompiler__Source__DESTRUCT(&buffer);
  return module;
}

typedef Handle (*ResolveModuleCallback)(Handle context, Handle specifier, Handle attributes,
                                        Handle referrer);
int v8__Module__InstantiateModule(Handle, Handle context, ResolveModuleCallback, void *source);

int bv8_module_instantiate(Handle module, Handle context, ResolveModuleCallback resolve) {
  return v8__Module__InstantiateModule(module, context, resolve, NULL);
}

/* --- Strings and ArrayBuffer -------------------------------------------------------------------------- */

Handle v8__String__NewFromUtf8(Isolate *, const char *, int type, int length);

/* Returns NULL if the text is longer than V8 allows. */
Handle bv8_string_new(Isolate *isolate, const char *text, size_t length) {
  if (length > INT_MAX) return NULL;
  return v8__String__NewFromUtf8(isolate, text, 0, (int)length);
}

static size_t clamp(size_t length, size_t offset, size_t wanted) {
  if (offset >= length) return 0;
  return wanted < length - offset ? wanted : length - offset;
}

size_t bv8_array_buffer_read(Handle buffer, size_t offset, uint8_t *out, size_t length) {
  size_t n = clamp(v8__ArrayBuffer__ByteLength(buffer), offset, length);
  if (n) memcpy(out, (const uint8_t *)v8__ArrayBuffer__Data(buffer) + offset, n);
  return n;
}

size_t bv8_array_buffer_write(Handle buffer, size_t offset, const uint8_t *bytes, size_t length) {
  size_t n = clamp(v8__ArrayBuffer__ByteLength(buffer), offset, length);
  if (n) memcpy((uint8_t *)v8__ArrayBuffer__Data(buffer) + offset, bytes, n);
  return n;
}

/* --- External ------------------------------------------------------------------------------ */

Handle v8__External__New(Isolate *, void *value);
void *v8__External__Value(Handle);

Handle bv8_external_new(Isolate *isolate, uint64_t value) {
  return v8__External__New(isolate, (void *)(uintptr_t)value);
}

uint64_t bv8_external_value(Handle external) { return (uintptr_t)v8__External__Value(external); }

/* --- Backing stores ----------------------------------------------------------------------- */

/* One reference to a backing store. */
typedef SharedPtr StoreRef;

static StoreRef *store_ref(SharedPtr shared) {
  StoreRef *self = malloc(sizeof(StoreRef));
  if (!self) abort();
  *self = shared;
  return self;
}

static StoreRef *store_ref_from_unique(BackingStore *store) {
  return store ? store_ref(std__shared_ptr__v8__BackingStore__CONVERT__std__unique_ptr(store)) : NULL;
}

static BackingStore *store_of(const StoreRef *self) {
  return std__shared_ptr__v8__BackingStore__get(self);
}

/* Returns NULL if there is not enough memory, or ends the process if `or_die`. */
StoreRef *bv8_backing_store_new(Isolate *isolate, size_t length, bool shared, bool or_die) {
  const int zero_initialized = 0;
  return store_ref_from_unique(
      shared ? v8__SharedArrayBuffer__NewBackingStore__with_mode(isolate, length, zero_initialized, or_die)
             : v8__ArrayBuffer__NewBackingStore__with_mode(isolate, length, zero_initialized, or_die));
}

StoreRef *bv8_backing_store_new_resizable(size_t length, size_t max_length) {
  bv8_initialize();
  return store_ref_from_unique(v8__ArrayBuffer__NewResizableBackingStore(length, max_length));
}

static void free_bytes(void *data, size_t length, void *deleter_data) {
  (void)length, (void)deleter_data;
  free(data);
}

StoreRef *bv8_backing_store_from_bytes(const uint8_t *bytes, size_t length, bool shared) {
  bv8_initialize();
  void *data = malloc(length ? length : 1);
  if (!data) abort();
  if (length) memcpy(data, bytes, length);
  return store_ref_from_unique(
      shared ? v8__SharedArrayBuffer__NewBackingStore__with_data(data, length, free_bytes, NULL)
             : v8__ArrayBuffer__NewBackingStore__with_data(data, length, free_bytes, NULL));
}

StoreRef *bv8_backing_store_of(Handle buffer, bool shared) {
  return store_ref(shared ? v8__SharedArrayBuffer__GetBackingStore(buffer)
                          : v8__ArrayBuffer__GetBackingStore(buffer));
}

Handle bv8_backing_store_to_buffer(Isolate *isolate, const StoreRef *store, bool shared) {
  return shared ? v8__SharedArrayBuffer__New__with_backing_store(isolate, store)
                : v8__ArrayBuffer__New__with_backing_store(isolate, store);
}

StoreRef *bv8_backing_store_clone(const StoreRef *store) {
  return store_ref(std__shared_ptr__v8__BackingStore__COPY(store));
}

void bv8_backing_store_release(StoreRef *store) {
  std__shared_ptr__v8__BackingStore__reset(store);
  free(store);
}

size_t bv8_backing_store_use_count(const StoreRef *store) {
  return (size_t)std__shared_ptr__v8__BackingStore__use_count(store);
}

size_t bv8_backing_store_byte_length(const StoreRef *store) {
  return v8__BackingStore__ByteLength(store_of(store));
}

size_t bv8_backing_store_max_byte_length(const StoreRef *store) {
  return v8__BackingStore__MaxByteLength(store_of(store));
}

bool bv8_backing_store_is_shared(const StoreRef *store) {
  return v8__BackingStore__IsShared(store_of(store));
}

bool bv8_backing_store_is_resizable(const StoreRef *store) {
  return v8__BackingStore__IsResizableByUserJavaScript(store_of(store));
}

/* JavaScript on other threads can access shared memory at the same time, so use atomic accesses. */
size_t bv8_backing_store_read(const StoreRef *store, size_t offset, uint8_t *out, size_t length) {
  const BackingStore *self = store_of(store);
  size_t n = clamp(v8__BackingStore__ByteLength(self), offset, length);
  if (!n) return 0;
  const uint8_t *from = (const uint8_t *)v8__BackingStore__Data(self) + offset;
  if (!v8__BackingStore__IsShared(self)) {
    memcpy(out, from, n);
  } else {
    for (size_t i = 0; i < n; i++) out[i] = __atomic_load_n(from + i, __ATOMIC_RELAXED);
  }
  return n;
}

size_t bv8_backing_store_write(const StoreRef *store, size_t offset, const uint8_t *bytes,
                               size_t length) {
  const BackingStore *self = store_of(store);
  size_t n = clamp(v8__BackingStore__ByteLength(self), offset, length);
  if (!n) return 0;
  uint8_t *to = (uint8_t *)v8__BackingStore__Data(self) + offset;
  if (!v8__BackingStore__IsShared(self)) {
    memcpy(to, bytes, n);
  } else {
    for (size_t i = 0; i < n; i++) __atomic_store_n(to + i, bytes[i], __ATOMIC_RELAXED);
  }
  return n;
}
