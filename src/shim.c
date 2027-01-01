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

/* --- Bytes -------------------------------------------------------------------------------- */

/* A copy of bytes whose length Blood cannot know in advance. `bv8_bytes_take` frees it. */
typedef struct {
  size_t length;
  uint8_t data[];
} Bytes;

static Bytes *bytes_new(const void *data, size_t length) {
  Bytes *self = malloc(sizeof(Bytes) + length);
  if (!self) abort();
  self->length = length;
  if (length) memcpy(self->data, data, length);
  return self;
}

size_t bv8_bytes_length(const Bytes *self) { return self->length; }

void bv8_bytes_take(Bytes *self, uint8_t *out, size_t length) {
  if (length != self->length) abort();
  if (length) memcpy(out, self->data, length);
  free(self);
}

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

/* What must act when its isolate goes away. Nodes form a circular list with the `Annex` as head. */
typedef struct Node {
  struct Node *previous, *next;
} Node;

static void node_init(Node *node) { node->previous = node->next = node; }

static void node_link(Node *head, Node *node) {
  node->previous = head;
  node->next = head->next;
  head->next->previous = node;
  head->next = node;
}

static void node_unlink(Node *node) {
  node->previous->next = node->next;
  node->next->previous = node->previous;
  node_init(node);
}

/* `v8::StartupData`. */
typedef struct {
  const char *data;
  int raw_size;
} StartupData;
typedef struct SnapshotCreator SnapshotCreator;
typedef void (*PromiseRejectCallback)(Handle promise, int event, Handle value);

/* Outlives its isolate for as long as a handle refers to it, so that releasing a handle after the
 * isolate is gone is harmless. An isolate and its handles stay on one thread. */
typedef struct {
  Isolate *isolate; /* NULL once disposed. */
  size_t handles;   /* Globals, weak handles and Wasm streams. */
  Node weaks, streams;
  PromiseRejectCallback on_promise_reject;
  SnapshotCreator *creator; /* NULL unless this isolate makes a snapshot. */
  StartupData blob;         /* Owns `data`. */
  uint64_t *external_references;
} Annex;

static void annex_free(Annex *annex) {
  free((void *)annex->blob.data);
  free(annex->external_references);
  free(annex);
}

static void annex_release(Annex *annex) {
  if (--annex->handles == 0 && !annex->isolate) annex_free(annex);
}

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

void v8__SnapshotCreator__CONSTRUCT(SnapshotCreator *, const void *params);
void v8__SnapshotCreator__DESTRUCT(SnapshotCreator *);
Isolate *v8__SnapshotCreator__GetIsolate(const SnapshotCreator *);
StartupData v8__SnapshotCreator__CreateBlob(SnapshotCreator *, int function_code_handling);
void v8__SnapshotCreator__SetDefaultContext(SnapshotCreator *, Handle context);
size_t v8__SnapshotCreator__AddContext(SnapshotCreator *, Handle context);
size_t v8__SnapshotCreator__AddData_to_isolate(SnapshotCreator *, Handle);
size_t v8__SnapshotCreator__AddData_to_context(SnapshotCreator *, Handle context, Handle);
bool v8__StartupData__CanBeRehashed(const StartupData *);
bool v8__StartupData__IsValid(const StartupData *);
void v8__StartupData__data__DELETE(const char *);
void v8__Isolate__Enter(Isolate *);
void v8__Isolate__Exit(Isolate *);
Isolate *v8__Isolate__GetCurrent(void);

/* V8 reads a header of fixed size without looking at the length. */
static bool has_header(size_t length) { return length >= 128 && length <= INT_MAX; }

/* Whether the running version of V8 made this blob. */
bool bv8_startup_data_is_valid(const uint8_t *blob, size_t length) {
  StartupData data = {(const char *)blob, (int)length};
  return has_header(length) && v8__StartupData__IsValid(&data);
}

bool bv8_startup_data_can_be_rehashed(const uint8_t *blob, size_t length) {
  StartupData data = {(const char *)blob, (int)length};
  return has_header(length) && v8__StartupData__CanBeRehashed(&data);
}

Isolate *bv8_isolate_new(size_t initial_heap, size_t max_heap, bool snapshot_creator,
                         const uint8_t *blob, size_t length, const uint64_t *references,
                         size_t elements_len) {
  bv8_initialize();
  Annex *annex = calloc(1, sizeof(Annex));
  if (!annex || v8__Isolate__CreateParams__SIZEOF() != sizeof(CreateParams)) abort();
  node_init(&annex->weaks);
  node_init(&annex->streams);
  CreateParams params;
  v8__Isolate__CreateParams__CONSTRUCT(&params);
  if (max_heap > 0) {
    v8__ResourceConstraints__ConfigureDefaultsFromHeapSize(params.constraints, initial_heap,
                                                          max_heap);
  }
  if (length > 0) {
    char *copy = malloc(length);
    if (!copy) abort();
    memcpy(copy, blob, length);
    annex->blob = (StartupData){copy, (int)length};
    params.snapshot_blob = &annex->blob;
  }
  if (elements_len > 0) {
    /* V8 reads up to a terminating zero, for as long as the isolate lives. */
    annex->external_references = calloc(elements_len + 1, sizeof(uint64_t));
    if (!annex->external_references) abort();
    memcpy(annex->external_references, references, elements_len * sizeof(uint64_t));
    params.external_references = annex->external_references;
  }
  /* Shared, because a backing store can outlive the isolate and needs the allocator to free itself. */
  params.array_buffer_allocator_shared =
      std__shared_ptr__v8__ArrayBuffer__Allocator__CONVERT__std__unique_ptr(
          v8__ArrayBuffer__Allocator__NewDefaultAllocator());
  Isolate *isolate;
  if (snapshot_creator) {
    annex->creator = malloc(sizeof(size_t)); /* The size in rusty_v8's snapshot.rs. */
    if (!annex->creator) abort();
    v8__SnapshotCreator__CONSTRUCT(annex->creator, &params);
    isolate = v8__SnapshotCreator__GetIsolate(annex->creator);
    v8__Isolate__Exit(isolate); /* The constructor enters it, but here only a scope does. */
  } else {
    isolate = v8__Isolate__New(&params);
  }
  std__shared_ptr__v8__ArrayBuffer__Allocator__reset(&params.array_buffer_allocator_shared);
  annex->isolate = isolate;
  v8__Isolate__SetData(isolate, 0, annex);
  return isolate;
}

Isolate *bv8_isolate_current(void) { return v8__Isolate__GetCurrent(); }

bool bv8_isolate_is_snapshot_creator(Isolate *isolate) { return annex_of(isolate)->creator; }

/* How many globals, weak handles and Wasm streams of this isolate exist. */
size_t bv8_isolate_handle_count(Isolate *isolate) { return annex_of(isolate)->handles; }

static void streams_reset(Annex *);
static void weaks_finalize(Annex *);

/* With `make_blob`, this returns the snapshot, or NULL if V8 could not make one. */
static Bytes *isolate_end(Isolate *isolate, bool make_blob, bool keep_function_code) {
  Annex *annex = annex_of(isolate);
  Bytes *bytes = NULL;
  streams_reset(annex);
  if (annex->creator) {
    v8__Isolate__Enter(isolate); /* The destructor exits it. */
    if (make_blob) {
      StartupData blob = v8__SnapshotCreator__CreateBlob(annex->creator, keep_function_code);
      if (blob.data) bytes = bytes_new(blob.data, (size_t)blob.raw_size);
      v8__StartupData__data__DELETE(blob.data);
    }
    v8__Platform__NotifyIsolateShutdown(platform, isolate);
    v8__SnapshotCreator__DESTRUCT(annex->creator);
    free(annex->creator);
  } else {
    v8__Platform__NotifyIsolateShutdown(platform, isolate);
    v8__Isolate__Dispose(isolate);
  }
  annex->isolate = NULL;
  annex->handles++; /* A finalizer can release the last handle. */
  weaks_finalize(annex);
  annex_release(annex);
  return bytes;
}

void bv8_isolate_dispose(Isolate *isolate) { isolate_end(isolate, false, false); }

Bytes *bv8_isolate_create_blob(Isolate *isolate, bool keep_function_code) {
  return isolate_end(isolate, true, keep_function_code);
}

void bv8_snapshot_set_default_context(Isolate *isolate, Handle context) {
  v8__SnapshotCreator__SetDefaultContext(annex_of(isolate)->creator, context);
}

size_t bv8_snapshot_add_context(Isolate *isolate, Handle context) {
  return v8__SnapshotCreator__AddContext(annex_of(isolate)->creator, context);
}

size_t bv8_snapshot_add_isolate_data(Isolate *isolate, Handle data) {
  return v8__SnapshotCreator__AddData_to_isolate(annex_of(isolate)->creator, data);
}

size_t bv8_snapshot_add_context_data(Isolate *isolate, Handle context, Handle data) {
  return v8__SnapshotCreator__AddData_to_context(annex_of(isolate)->creator, context, data);
}

/* The addresses of callbacks, for the table of external references. */
typedef void (*FunctionCallback)(const void *info);
typedef void (*AccessorNameGetterCallback)(Handle key, const void *info);
typedef void (*RustAccessorNameSetterCallback)(Handle key, Handle value, const void *info);

uint64_t bv8_address_of_function(FunctionCallback callback) { return (uintptr_t)callback; }
uint64_t bv8_address_of_getter(AccessorNameGetterCallback callback) { return (uintptr_t)callback; }
uint64_t bv8_address_of_setter(RustAccessorNameSetterCallback callback) { return (uintptr_t)callback; }

/* `v8::PromiseRejectMessage`. */
typedef struct {
  Handle promise;
  int event;
  Handle value;
} PromiseRejectMessage;

void v8__Isolate__SetPromiseRejectCallback(Isolate *, void (*)(PromiseRejectMessage));

static void on_promise_reject(PromiseRejectMessage message) {
  annex_of(v8__Isolate__GetCurrent())
      ->on_promise_reject(message.promise, message.event, message.value);
}

void bv8_isolate_set_promise_reject_callback(Isolate *isolate, PromiseRejectCallback callback) {
  annex_of(isolate)->on_promise_reject = callback;
  v8__Isolate__SetPromiseRejectCallback(isolate, on_promise_reject);
}

bool bv8_pump_message_loop(Isolate *isolate) {
  return v8__Platform__PumpMessageLoop(platform, isolate, false);
}

/* --- Global ------------------------------------------------------------------------------- */

Annex *bv8_global_retain(Isolate *isolate) {
  Annex *annex = annex_of(isolate);
  annex->handles++;
  return annex;
}

bool bv8_global_belongs_to(Annex *annex, Isolate *isolate) { return annex->isolate == isolate; }

void bv8_global_release(Annex *annex, Handle handle) {
  if (annex->isolate) v8__Global__Reset(handle);
  annex_release(annex);
}

/* --- Weak --------------------------------------------------------------------------------- */

typedef struct WeakCallbackInfo WeakCallbackInfo;
typedef void (*WeakCallback)(const WeakCallbackInfo *);
typedef void (*FinalizerCallback)(Isolate *isolate, uint64_t data);
typedef void (*GuaranteedFinalizerCallback)(uint64_t data);

Handle v8__Local__New(Isolate *, Handle);
Handle v8__Global__NewWeak(Isolate *, Handle, void *parameter, WeakCallback);
Isolate *v8__WeakCallbackInfo__GetIsolate(const WeakCallbackInfo *);
void *v8__WeakCallbackInfo__GetParameter(const WeakCallbackInfo *);
void v8__WeakCallbackInfo__SetSecondPassCallback(const WeakCallbackInfo *, WeakCallback);

typedef struct {
  Node node; /* First, so that a `Node *` in `Annex.weaks` is a `Weak *`. */
  Annex *annex;
  Handle handle; /* NULL once the object is gone. */
  FinalizerCallback finalizer;
  GuaranteedFinalizerCallback guaranteed;
  uint64_t data;
  bool pending;  /* V8 will call `weak_second_pass`. */
  bool released; /* Released while `pending`, so that function frees it. */
} Weak;

static void weak_free(Weak *self) {
  Annex *annex = self->annex;
  node_unlink(&self->node);
  free(self);
  annex_release(annex);
}

/* The finalizer may release `self`. */
static void weak_finalize(Weak *self, Isolate *isolate) {
  FinalizerCallback finalizer = self->finalizer;
  GuaranteedFinalizerCallback guaranteed = self->guaranteed;
  self->finalizer = NULL;
  self->guaranteed = NULL;
  if (guaranteed) guaranteed(self->data);
  else if (finalizer && isolate) finalizer(isolate, self->data);
}

static void weak_second_pass(const WeakCallbackInfo *info) {
  Weak *self = v8__WeakCallbackInfo__GetParameter(info);
  self->pending = false;
  if (self->released) weak_free(self);
  else weak_finalize(self, v8__WeakCallbackInfo__GetIsolate(info));
}

/* V8 requires this to reset the handle and forbids it to do anything else with the heap. */
static void weak_first_pass(const WeakCallbackInfo *info) {
  Weak *self = v8__WeakCallbackInfo__GetParameter(info);
  v8__Global__Reset(self->handle);
  self->handle = NULL;
  if (self->finalizer || self->guaranteed) {
    self->pending = true;
    v8__WeakCallbackInfo__SetSecondPassCallback(info, weak_second_pass);
  }
}

static void weaks_finalize(Annex *annex) {
  while (annex->weaks.next != &annex->weaks) {
    Weak *self = (Weak *)annex->weaks.next;
    node_unlink(&self->node);
    self->handle = NULL;
    if (self->released) weak_free(self);
    else weak_finalize(self, NULL);
  }
}

Weak *bv8_weak_new(Isolate *isolate, Handle object, FinalizerCallback finalizer_or_null,
                   GuaranteedFinalizerCallback guaranteed_or_null, uint64_t user_data) {
  Weak *self = calloc(1, sizeof(Weak));
  if (!self) abort();
  self->annex = annex_of(isolate);
  self->annex->handles++;
  self->finalizer = finalizer_or_null;
  self->guaranteed = guaranteed_or_null;
  self->data = user_data;
  node_link(&self->annex->weaks, &self->node);
  self->handle = v8__Global__NewWeak(isolate, object, self, weak_first_pass);
  return self;
}

bool bv8_weak_belongs_to(const Weak *self, Isolate *isolate) {
  return self->annex->isolate == isolate;
}

bool bv8_weak_is_empty(const Weak *self) { return !self->handle; }

Handle bv8_weak_get(const Weak *self, Isolate *isolate) {
  return self->handle ? v8__Local__New(isolate, self->handle) : NULL;
}

void bv8_weak_release(Weak *self) {
  if (self->handle && self->annex->isolate) v8__Global__Reset(self->handle);
  self->handle = NULL;
  if (self->pending && self->annex->isolate) self->released = true;
  else weak_free(self);
}

/* --- Escaping handles --------------------------------------------------------------------- */

Handle v8__Undefined(Isolate *);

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

/* `v8::ScriptCompiler::CachedData`, as in rusty_v8's script_compiler.rs. */
typedef struct {
  const uint8_t *data;
  int length;
  bool rejected;
  int buffer_policy;
} CachedData;

Handle v8__ScriptCompiler__CompileUnboundScript(Isolate *, void *source, int options, int no_cache);
Handle v8__ScriptCompiler__CompileFunction(Handle context, void *source, size_t, const Handle *, size_t,
                                           const Handle *, int options, int no_cache);
/* A `Source` that it is given to owns it. */
CachedData *v8__ScriptCompiler__CachedData__NEW(const uint8_t *, int length);
void v8__ScriptCompiler__CachedData__DELETE(CachedData *);
CachedData *v8__UnboundScript__CreateCodeCache(Handle);
CachedData *v8__UnboundModuleScript__CreateCodeCache(Handle);
CachedData *v8__Function__CreateCodeCache(Handle);

enum { SCRIPT, UNBOUND_SCRIPT, MODULE, FUNCTION };

/* `arguments` and `extensions` are only for a FUNCTION. An empty `cache` means no cache. */
Handle bv8_compile(int kind, Handle context, Isolate *isolate, Handle source, Handle name_or_null,
                   int line, int column, Handle host_options_or_null, const uint8_t *cache,
                   size_t length, int options, bool *rejected, const Handle arguments[],
                   size_t argument_count, const Handle extensions[], size_t extension_count) {
  Opaque origin, buffer;
  bool has_origin = name_or_null || kind == MODULE;
  if (has_origin) {
    v8__ScriptOrigin__CONSTRUCT(&origin, name_or_null ? name_or_null : v8__Undefined(isolate), line,
                                column, false, -1, NULL, false, false, kind == MODULE,
                                host_options_or_null);
  }
  CachedData *cached = length ? v8__ScriptCompiler__CachedData__NEW(cache, (int)length) : NULL;
  v8__ScriptCompiler__Source__CONSTRUCT(&buffer, source, has_origin ? &origin : NULL, cached);
  Handle result =
      kind == SCRIPT           ? v8__ScriptCompiler__Compile(context, &buffer, options, 0)
      : kind == UNBOUND_SCRIPT ? v8__ScriptCompiler__CompileUnboundScript(isolate, &buffer, options, 0)
      : kind == MODULE         ? v8__ScriptCompiler__CompileModule(isolate, &buffer, options, 0)
                               : v8__ScriptCompiler__CompileFunction(
                             context, &buffer, argument_count, arguments, extension_count,
                             extensions, options, 0);
  *rejected = cached && cached->rejected;
  v8__ScriptCompiler__Source__DESTRUCT(&buffer);
  return result;
}

/* Returns NULL if V8 cannot make a cache. */
Bytes *bv8_create_code_cache(int kind, Handle handle) {
  CachedData *cached = kind == UNBOUND_SCRIPT ? v8__UnboundScript__CreateCodeCache(handle)
                       : kind == MODULE       ? v8__UnboundModuleScript__CreateCodeCache(handle)
                                              : v8__Function__CreateCodeCache(handle);
  if (!cached) return NULL;
  Bytes *bytes = bytes_new(cached->data, (size_t)cached->length);
  v8__ScriptCompiler__CachedData__DELETE(cached);
  return bytes;
}

typedef Handle (*ResolveModuleCallback)(Handle context, Handle specifier, Handle attributes,
                                        Handle referrer);
int v8__Module__InstantiateModule(Handle, Handle context, ResolveModuleCallback, void *source);

int bv8_module_instantiate(Handle module, Handle context, ResolveModuleCallback resolve) {
  return v8__Module__InstantiateModule(module, context, resolve, NULL);
}

typedef struct {
  Handle module, message;
} StalledAwait;
size_t v8__Module__GetStalledTopLevelAwaitMessage(Handle, Isolate *, StalledAwait *, size_t);

/* Writes a module and a message for each `await` that never finished. Returns how many handles. */
size_t bv8_module_stalled_awaits(Handle module, Isolate *isolate, uint64_t *out, size_t capacity) {
  return 2 * v8__Module__GetStalledTopLevelAwaitMessage(module, isolate, (StalledAwait *)out,
                                                        capacity / 2);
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

/* --- Property descriptors ----------------------------------------------------------------- */

typedef struct PropertyDescriptor PropertyDescriptor;
void v8__PropertyDescriptor__CONSTRUCT(PropertyDescriptor *);
void v8__PropertyDescriptor__CONSTRUCT__Value(PropertyDescriptor *, Handle value);
void v8__PropertyDescriptor__CONSTRUCT__Value_Writable(PropertyDescriptor *, Handle value, bool writable);
void v8__PropertyDescriptor__CONSTRUCT__Get_Set(PropertyDescriptor *, Handle get, Handle set);
void v8__PropertyDescriptor__DESTRUCT(PropertyDescriptor *);
void v8__PropertyDescriptor__set_enumerable(PropertyDescriptor *, bool);
void v8__PropertyDescriptor__set_configurable(PropertyDescriptor *, bool);
bool v8__PropertyDescriptor__enumerable(const PropertyDescriptor *);
bool v8__PropertyDescriptor__configurable(const PropertyDescriptor *);
bool v8__PropertyDescriptor__writable(const PropertyDescriptor *);
bool v8__PropertyDescriptor__has_enumerable(const PropertyDescriptor *);
bool v8__PropertyDescriptor__has_configurable(const PropertyDescriptor *);
bool v8__PropertyDescriptor__has_writable(const PropertyDescriptor *);
bool v8__PropertyDescriptor__has_value(const PropertyDescriptor *);
bool v8__PropertyDescriptor__has_get(const PropertyDescriptor *);
bool v8__PropertyDescriptor__has_set(const PropertyDescriptor *);
Handle v8__PropertyDescriptor__value(const PropertyDescriptor *);
Handle v8__PropertyDescriptor__get(const PropertyDescriptor *);
Handle v8__PropertyDescriptor__set(const PropertyDescriptor *);
int v8__Object__DefineProperty(Handle object, Handle context, Handle key, PropertyDescriptor *);

/* The attributes are 0, 1, or -1 if absent. */
int bv8_object_define_property(Handle object, Handle context, Handle key, Handle value_or_null,
                               Handle get_or_null, Handle set_or_null, int writable, int enumerable,
                               int configurable) {
  size_t storage; /* The size is asserted in rusty_v8's binding.cc. */
  PropertyDescriptor *self = (PropertyDescriptor *)&storage;
  if (get_or_null || set_or_null) {
    v8__PropertyDescriptor__CONSTRUCT__Get_Set(self, get_or_null, set_or_null);
  } else if (writable >= 0) {
    v8__PropertyDescriptor__CONSTRUCT__Value_Writable(self, value_or_null, writable);
  } else if (value_or_null) {
    v8__PropertyDescriptor__CONSTRUCT__Value(self, value_or_null);
  } else {
    v8__PropertyDescriptor__CONSTRUCT(self);
  }
  if (enumerable >= 0) v8__PropertyDescriptor__set_enumerable(self, enumerable);
  if (configurable >= 0) v8__PropertyDescriptor__set_configurable(self, configurable);
  int result = v8__Object__DefineProperty(object, context, key, self);
  v8__PropertyDescriptor__DESTRUCT(self);
  return result;
}

/* These return NULL or -1 for an absent field. */
Handle bv8_property_descriptor_value(const PropertyDescriptor *self) {
  return v8__PropertyDescriptor__has_value(self) ? v8__PropertyDescriptor__value(self) : NULL;
}

Handle bv8_property_descriptor_get(const PropertyDescriptor *self) {
  return v8__PropertyDescriptor__has_get(self) ? v8__PropertyDescriptor__get(self) : NULL;
}

Handle bv8_property_descriptor_set(const PropertyDescriptor *self) {
  return v8__PropertyDescriptor__has_set(self) ? v8__PropertyDescriptor__set(self) : NULL;
}

int bv8_property_descriptor_writable(const PropertyDescriptor *self) {
  return v8__PropertyDescriptor__has_writable(self) ? v8__PropertyDescriptor__writable(self) : -1;
}

int bv8_property_descriptor_enumerable(const PropertyDescriptor *self) {
  return v8__PropertyDescriptor__has_enumerable(self) ? v8__PropertyDescriptor__enumerable(self) : -1;
}

int bv8_property_descriptor_configurable(const PropertyDescriptor *self) {
  return v8__PropertyDescriptor__has_configurable(self) ? v8__PropertyDescriptor__configurable(self)
                                                        : -1;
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

/* --- Wasm --------------------------------------------------------------------------------- */

typedef struct CompiledWasmModule CompiledWasmModule;
const uint8_t *v8__CompiledWasmModule__GetWireBytesRef(CompiledWasmModule *, size_t *length);
const char *v8__CompiledWasmModule__SourceUrl(CompiledWasmModule *, size_t *length);

Bytes *bv8_compiled_wasm_module_wire_bytes(CompiledWasmModule *self) {
  size_t length;
  const uint8_t *data = v8__CompiledWasmModule__GetWireBytesRef(self, &length);
  return bytes_new(data, length);
}

Bytes *bv8_compiled_wasm_module_source_url(CompiledWasmModule *self) {
  size_t length;
  const char *data = v8__CompiledWasmModule__SourceUrl(self, &length);
  return bytes_new(data, length);
}

/* V8 requires a terminating zero although it also takes the length. */
static char *c_string(const char *text, size_t length) {
  char *copy = malloc(length + 1);
  if (!copy) abort();
  if (length) memcpy(copy, text, length);
  copy[length] = 0;
  return copy;
}

void v8__WasmStreaming__Unpack(Isolate *, Handle value, SharedPtr *);
void v8__WasmStreaming__shared_ptr_DESTRUCT(SharedPtr *);
void v8__WasmStreaming__OnBytesReceived(SharedPtr *, const uint8_t *, size_t);
void v8__WasmStreaming__Finish(SharedPtr *, void *caching_callback);
void v8__WasmStreaming__Abort(SharedPtr *, Handle exception);
void v8__WasmStreaming__SetUrl(SharedPtr *, const char *, size_t);

/* A `v8::WasmStreaming`. V8's part refers to the isolate, so it ends before the isolate does. */
typedef struct {
  Node node; /* First, so that a `Node *` in `Annex.streams` is a `WasmStream *`. */
  Annex *annex;
  SharedPtr inner;
} WasmStream;

static void streams_reset(Annex *annex) {
  while (annex->streams.next != &annex->streams) {
    WasmStream *self = (WasmStream *)annex->streams.next;
    node_unlink(&self->node);
    v8__WasmStreaming__shared_ptr_DESTRUCT(&self->inner);
  }
}

WasmStream *bv8_wasm_streaming_unpack(Isolate *isolate, Handle value) {
  WasmStream *self = malloc(sizeof(WasmStream));
  if (!self) abort();
  self->annex = annex_of(isolate);
  self->annex->handles++;
  node_link(&self->annex->streams, &self->node);
  v8__WasmStreaming__Unpack(isolate, value, &self->inner);
  return self;
}

bool bv8_wasm_streaming_belongs_to(const WasmStream *self, Isolate *isolate) {
  return self->annex->isolate == isolate;
}

void bv8_wasm_streaming_on_bytes_received(WasmStream *self, const uint8_t *bytes, size_t length) {
  v8__WasmStreaming__OnBytesReceived(&self->inner, bytes, length);
}

void bv8_wasm_streaming_set_url(WasmStream *self, const char *url, size_t length) {
  char *copy = c_string(url, length);
  v8__WasmStreaming__SetUrl(&self->inner, copy, length);
  free(copy);
}

/* Frees `self`, also after its isolate is gone. */
void bv8_wasm_streaming_release(WasmStream *self) {
  Annex *annex = self->annex;
  if (annex->isolate) {
    node_unlink(&self->node);
    v8__WasmStreaming__shared_ptr_DESTRUCT(&self->inner);
  }
  free(self);
  annex_release(annex);
}

void bv8_wasm_streaming_finish(WasmStream *self) { v8__WasmStreaming__Finish(&self->inner, NULL); }

void bv8_wasm_streaming_abort(WasmStream *self, Handle exception_or_null) {
  v8__WasmStreaming__Abort(&self->inner, exception_or_null);
}

typedef struct WasmModuleCompilation WasmModuleCompilation;
typedef void (*WasmResolutionCallback)(uint64_t data, Handle module, Handle error);
WasmModuleCompilation *v8__WasmModuleCompilation__NEW(void);
void v8__WasmModuleCompilation__DELETE(WasmModuleCompilation *);
void v8__WasmModuleCompilation__SetUrl(WasmModuleCompilation *, const char *, size_t);
void v8__WasmModuleCompilation__Finish(WasmModuleCompilation *, Isolate *, void *caching_callback,
                                       void (*resolve)(void *, Handle module, Handle error), void *data,
                                       void (*drop)(void *));

typedef struct {
  WasmResolutionCallback callback;
  uint64_t data;
} WasmResolution;

static void wasm_resolve(void *data, Handle module, Handle error) {
  const WasmResolution *self = data;
  self->callback(self->data, module, error);
}

WasmModuleCompilation *bv8_wasm_module_compilation_new(void) {
  bv8_initialize();
  return v8__WasmModuleCompilation__NEW();
}

void bv8_wasm_module_compilation_set_url(WasmModuleCompilation *self, const char *url, size_t length) {
  char *copy = c_string(url, length);
  v8__WasmModuleCompilation__SetUrl(self, copy, length);
  free(copy);
}

void bv8_wasm_module_compilation_finish(WasmModuleCompilation *self, Isolate *isolate,
                                        WasmResolutionCallback callback, uint64_t user_data) {
  WasmResolution *resolution = malloc(sizeof(WasmResolution));
  if (!resolution) abort();
  *resolution = (WasmResolution){callback, user_data};
  v8__WasmModuleCompilation__Finish(self, isolate, NULL, wasm_resolve, resolution, free);
  v8__WasmModuleCompilation__DELETE(self);
}
