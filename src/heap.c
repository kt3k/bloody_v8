/* Heap limits, statistics, snapshots, and calls from other threads. */
#include <stdatomic.h>

#include "shim.h"


typedef bool (*HeapChunkCallback)(uint64_t data, const uint8_t *chunk, size_t length);
typedef uint64_t (*NearHeapLimitCallback)(uint64_t data, uint64_t current_limit,
                                          uint64_t initial_limit);
typedef void (*GCCallback)(Isolate *, int types, int flags, uint64_t data);
typedef void (*InterruptCallback)(Isolate *, uint64_t data);

void v8__HeapProfiler__TakeHeapSnapshot(Isolate *,
                                        bool (*)(void *, const uint8_t *, size_t), void *);
void v8__Isolate__AddNearHeapLimitCallback(Isolate *, NearHeapLimitCallback, void *data);
void v8__Isolate__RemoveNearHeapLimitCallback(Isolate *, NearHeapLimitCallback, size_t limit);
void v8__Isolate__AddGCPrologueCallback(Isolate *, GCCallback, void *data, int types);
void v8__Isolate__AddGCEpilogueCallback(Isolate *, GCCallback, void *data, int types);
void v8__Isolate__RemoveGCPrologueCallback(Isolate *, GCCallback, void *data);
void v8__Isolate__RemoveGCEpilogueCallback(Isolate *, GCCallback, void *data);
bool v8__Isolate__GetHeapSpaceStatistics(Isolate *, void *, size_t index);
bool v8__Isolate__GetHeapCodeAndMetadataStatistics(Isolate *, void *);
void v8__Isolate__RequestInterrupt(Isolate *, InterruptCallback, void *data);
void v8__Isolate__TerminateExecution(Isolate *);
void v8__Isolate__CancelTerminateExecution(Isolate *);
bool v8__Isolate__IsExecutionTerminating(Isolate *);

static void *pointer(uint64_t data) { return (void *)(uintptr_t)data; }

/* --- Snapshots ---------------------------------------------------------------------------- */

typedef struct {
  HeapChunkCallback callback;
  uint64_t data;
} ChunkSink;

/* V8 marks the end with a call that has no bytes. */
static bool snapshot_chunk(void *raw, const uint8_t *chunk, size_t length) {
  ChunkSink *sink = raw;
  return length == 0 || sink->callback(sink->data, chunk, length);
}

void bv8_heap_snapshot_stream(Isolate *isolate, HeapChunkCallback callback, uint64_t user_data) {
  ChunkSink sink = {callback, user_data};
  v8__HeapProfiler__TakeHeapSnapshot(isolate, snapshot_chunk, &sink);
}

typedef struct {
  uint8_t *data;
  size_t length, capacity;
} Buffer;

static bool buffer_append(void *raw, const uint8_t *chunk, size_t length) {
  Buffer *self = raw;
  if (length > self->capacity - self->length) {
    self->capacity = 2 * (self->length + length);
    self->data = realloc(self->data, self->capacity);
    if (!self->data) abort();
  }
  if (length) memcpy(self->data + self->length, chunk, length);
  self->length += length;
  return true;
}

Bytes *bv8_heap_snapshot(Isolate *isolate) {
  Buffer buffer = {0};
  v8__HeapProfiler__TakeHeapSnapshot(isolate, buffer_append, &buffer);
  Bytes *bytes = bytes_new(buffer.data, buffer.length);
  free(buffer.data);
  return bytes;
}

/* --- Statistics --------------------------------------------------------------------------- */

/* Writes the numbers and the name of the space. Returns the length of the name, or 0 if there is no
 * such space. */
size_t bv8_heap_space_statistics(Isolate *isolate, size_t index, uint64_t *numbers, char *out,
                                 size_t capacity) {
  struct {
    const char *name;
    size_t numbers[4];
  } space = {0};
  if (!v8__Isolate__GetHeapSpaceStatistics(isolate, &space, index) || !space.name) return 0;
  for (int i = 0; i < 4; i++) numbers[i] = space.numbers[i];
  size_t length = strlen(space.name);
  if (length > capacity) length = capacity;
  memcpy(out, space.name, length);
  return length;
}

bool bv8_heap_code_statistics(Isolate *isolate, uint64_t *numbers) {
  size_t code[4] = {0};
  if (!v8__Isolate__GetHeapCodeAndMetadataStatistics(isolate, &code)) return false;
  for (int i = 0; i < 4; i++) numbers[i] = code[i];
  return true;
}

/* --- Callbacks ---------------------------------------------------------------------------- */

void bv8_add_near_heap_limit_callback(Isolate *isolate, NearHeapLimitCallback callback,
                                      uint64_t user_data) {
  v8__Isolate__AddNearHeapLimitCallback(isolate, callback, pointer(user_data));
}

void bv8_remove_near_heap_limit_callback(Isolate *isolate, NearHeapLimitCallback callback,
                                         size_t heap_limit) {
  v8__Isolate__RemoveNearHeapLimitCallback(isolate, callback, heap_limit);
}

void bv8_add_gc_callback(Isolate *isolate, bool epilogue, GCCallback callback, uint64_t user_data,
                         int types) {
  (epilogue ? v8__Isolate__AddGCEpilogueCallback : v8__Isolate__AddGCPrologueCallback)(
      isolate, callback, pointer(user_data), types);
}

void bv8_remove_gc_callback(Isolate *isolate, bool epilogue, GCCallback callback,
                            uint64_t user_data) {
  (epilogue ? v8__Isolate__RemoveGCEpilogueCallback : v8__Isolate__RemoveGCPrologueCallback)(
      isolate, callback, pointer(user_data));
}

/* --- Other threads ------------------------------------------------------------------------ */

/* The lock keeps the isolate alive while another thread uses it. */
struct Remote {
  atomic_size_t references;
  pthread_mutex_t lock;
  Isolate *isolate; /* NULL once the isolate is being disposed. */
};

Remote *remote_new(Isolate *isolate) {
  Remote *self = allocate(sizeof(Remote));
  atomic_init(&self->references, 1);
  if (pthread_mutex_init(&self->lock, NULL)) abort();
  self->isolate = isolate;
  return self;
}

static void remote_release(Remote *self) {
  if (atomic_fetch_sub(&self->references, 1) > 1) return;
  pthread_mutex_destroy(&self->lock);
  free(self);
}

void remote_close(Remote *self) {
  pthread_mutex_lock(&self->lock);
  self->isolate = NULL;
  pthread_mutex_unlock(&self->lock);
  remote_release(self);
}

Remote *bv8_remote_of(Isolate *isolate) {
  Remote *self = annex_of(isolate)->remote;
  atomic_fetch_add(&self->references, 1);
  return self;
}

Remote *bv8_remote_share(Remote *self) {
  atomic_fetch_add(&self->references, 1);
  return self;
}

void bv8_remote_release(Remote *self) { remote_release(self); }

/* Each of these returns false if the isolate is gone. */
bool bv8_remote_terminate_execution(Remote *self) {
  pthread_mutex_lock(&self->lock);
  bool ok = self->isolate;
  if (ok) v8__Isolate__TerminateExecution(self->isolate);
  pthread_mutex_unlock(&self->lock);
  return ok;
}

bool bv8_remote_cancel_terminate_execution(Remote *self) {
  pthread_mutex_lock(&self->lock);
  bool ok = self->isolate;
  if (ok) v8__Isolate__CancelTerminateExecution(self->isolate);
  pthread_mutex_unlock(&self->lock);
  return ok;
}

bool bv8_remote_is_execution_terminating(Remote *self) {
  pthread_mutex_lock(&self->lock);
  bool terminating = self->isolate && v8__Isolate__IsExecutionTerminating(self->isolate);
  pthread_mutex_unlock(&self->lock);
  return terminating;
}

bool bv8_remote_request_interrupt(Remote *self, InterruptCallback callback, uint64_t user_data) {
  pthread_mutex_lock(&self->lock);
  bool ok = self->isolate;
  if (ok) v8__Isolate__RequestInterrupt(self->isolate, callback, pointer(user_data));
  pthread_mutex_unlock(&self->lock);
  return ok;
}
