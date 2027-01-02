/* Microtask queues, scopes that control JavaScript, and the slots of isolates and contexts. */
#include "shim.h"

typedef struct MicrotaskQueue MicrotaskQueue;
typedef struct Root Root; /* rusty_v8's `MicrotaskQueueHandle`. */

Root *v8__MicrotaskQueueHandle__New(Isolate *, int policy);
void v8__MicrotaskQueueHandle__DELETE(Root *);
MicrotaskQueue *v8__MicrotaskQueueHandle__Get(const Root *);
bool v8__MicrotaskQueue__BelongsTo(const MicrotaskQueue *, Isolate *);
void v8__MicrotaskQueue__PerformCheckpoint(Isolate *, MicrotaskQueue *);
void v8__MicrotaskQueue__EnqueueMicrotask(Isolate *, MicrotaskQueue *, Handle function);
bool v8__MicrotaskQueue__IsRunningMicrotasks(MicrotaskQueue *);
Handle v8__Context__New(Isolate *, Handle template, Handle global, MicrotaskQueue *);
MicrotaskQueue *v8__Context__GetMicrotaskQueue(Handle);
void v8__Context__SetMicrotaskQueue(Handle, MicrotaskQueue *);

/* Keeps a queue alive. */
typedef struct QueueRoot {
  Node node;
  Annex *annex;
  Root *root; /* NULL once the isolate is disposed. */
} QueueRoot;

QueueRoot *bv8_queue_new(Isolate *isolate, int policy) {
  QueueRoot *self = allocate(sizeof(QueueRoot));
  self->annex = annex_of(isolate);
  self->annex->handles++;
  self->root = v8__MicrotaskQueueHandle__New(isolate, policy);
  node_link(&self->annex->queues, &self->node);
  return self;
}

static void queue_close(QueueRoot *self) {
  if (!self->root) return;
  v8__MicrotaskQueueHandle__DELETE(self->root);
  self->root = NULL;
  node_unlink(&self->node);
}

void bv8_queue_release(QueueRoot *self) {
  queue_close(self);
  annex_release(self->annex);
  free(self);
}

void queues_close(Annex *annex) {
  while (annex->queues.next != &annex->queues) queue_close((QueueRoot *)annex->queues.next);
}

/* The address of a queue is a mere number in Blood. `BelongsTo` compares it with the queues of the
 * isolate that are alive, so a stale number does no harm. */

uint64_t bv8_queue_address(const QueueRoot *self) {
  return self->root ? (uintptr_t)v8__MicrotaskQueueHandle__Get(self->root) : 0;
}

/* Returns 0 if the global object of the context was detached. */
uint64_t bv8_queue_of(Handle context) {
  return (uintptr_t)v8__Context__GetMicrotaskQueue(context);
}

static MicrotaskQueue *queue_at(Isolate *isolate, uint64_t address) {
  MicrotaskQueue *queue = (MicrotaskQueue *)(uintptr_t)address;
  return queue && v8__MicrotaskQueue__BelongsTo(queue, isolate) ? queue : NULL;
}

/* The functions below return false if there is no such queue. */

bool bv8_queue_exists(Isolate *isolate, uint64_t address) { return queue_at(isolate, address); }

bool bv8_queue_enqueue(Isolate *isolate, uint64_t address, Handle function) {
  MicrotaskQueue *queue = queue_at(isolate, address);
  if (queue) v8__MicrotaskQueue__EnqueueMicrotask(isolate, queue, function);
  return queue;
}

bool bv8_queue_perform_checkpoint(Isolate *isolate, uint64_t address) {
  MicrotaskQueue *queue = queue_at(isolate, address);
  if (queue) v8__MicrotaskQueue__PerformCheckpoint(isolate, queue);
  return queue;
}

bool bv8_queue_is_running(Isolate *isolate, uint64_t address) {
  MicrotaskQueue *queue = queue_at(isolate, address);
  return queue && v8__MicrotaskQueue__IsRunningMicrotasks(queue);
}

bool bv8_context_set_queue(Isolate *isolate, Handle context, uint64_t address) {
  MicrotaskQueue *queue = queue_at(isolate, address);
  if (!queue || !v8__Context__GetMicrotaskQueue(context)) return false;
  v8__Context__SetMicrotaskQueue(context, queue);
  return true;
}

/* A `queue` of 0 means the one of the isolate. */
Handle bv8_context_new(Isolate *isolate, Handle template_or_null, uint64_t queue) {
  return v8__Context__New(isolate, template_or_null, NULL, queue_at(isolate, queue));
}

/* --- Slots -------------------------------------------------------------------------------- */

uint32_t v8__Isolate__GetNumberOfDataSlots(Isolate *);
void *v8__Isolate__GetData(Isolate *, uint32_t slot);
void v8__Isolate__SetData(Isolate *, uint32_t slot, void *);
uint32_t v8__Context__GetNumberOfEmbedderDataFields(Handle);
void *v8__Context__GetAlignedPointerFromEmbedderData(Handle, int index, uint16_t tag);
void v8__Context__SetAlignedPointerInEmbedderData(Handle, int index, void *, uint16_t tag);

/* The first slot holds the `Annex`. */
uint32_t bv8_isolate_data_slots(Isolate *isolate) {
  return v8__Isolate__GetNumberOfDataSlots(isolate) - 1;
}

uint64_t bv8_isolate_get_data(Isolate *isolate, uint32_t slot) {
  return (uintptr_t)v8__Isolate__GetData(isolate, slot + 1);
}

void bv8_isolate_set_data(Isolate *isolate, uint32_t slot, uint64_t number) {
  v8__Isolate__SetData(isolate, slot + 1, (void *)(uintptr_t)number);
}

uint64_t bv8_context_get_pointer(Handle context, int index) {
  if ((uint32_t)index >= v8__Context__GetNumberOfEmbedderDataFields(context)) return 0;
  return (uintptr_t)v8__Context__GetAlignedPointerFromEmbedderData(context, index, 0);
}

void bv8_context_set_pointer(Handle context, int index, uint64_t number) {
  v8__Context__SetAlignedPointerInEmbedderData(context, index, (void *)(uintptr_t)number, 0);
}

/* --- Whether JavaScript may run ------------------------------------------------------------ */

typedef struct ExecutionScope {
  uint64_t words[2];
} ExecutionScope;

void v8__DisallowJavascriptExecutionScope__CONSTRUCT(ExecutionScope *, Isolate *, int on_failure);
void v8__DisallowJavascriptExecutionScope__DESTRUCT(ExecutionScope *);
void v8__AllowJavascriptExecutionScope__CONSTRUCT(ExecutionScope *, Isolate *);
void v8__AllowJavascriptExecutionScope__DESTRUCT(ExecutionScope *);

void bv8_execution_scope_construct(ExecutionScope *self, Isolate *isolate, bool allow,
                                   int on_failure) {
  if (allow) v8__AllowJavascriptExecutionScope__CONSTRUCT(self, isolate);
  else v8__DisallowJavascriptExecutionScope__CONSTRUCT(self, isolate, on_failure);
}

void bv8_execution_scope_destruct(ExecutionScope *self, bool allow) {
  (allow ? v8__AllowJavascriptExecutionScope__DESTRUCT
         : v8__DisallowJavascriptExecutionScope__DESTRUCT)(self);
}

/* --- Imports of the source phase ----------------------------------------------------------- */

typedef Handle (*ResolveModuleCallback)(Handle context, Handle specifier, Handle attributes,
                                        Handle referrer);
/* In thunks.c. */
int module_instantiate(Handle module, Handle context, ResolveModuleCallback resolve,
                       ResolveModuleCallback resolve_source);
Handle v8__String__NewFromUtf8(Isolate *, const char *, int type, int length);
Handle v8__Exception__SyntaxError(Handle message);
Handle v8__Isolate__ThrowException(Isolate *, Handle);
Isolate *v8__Isolate__GetCurrent(void);

static Handle refuse_source(Handle context, Handle specifier, Handle attributes, Handle referrer) {
  (void)context, (void)specifier, (void)attributes, (void)referrer;
  Isolate *isolate = v8__Isolate__GetCurrent();
  const char *message = "This program does not support source phase imports.";
  v8__Isolate__ThrowException(
      isolate, v8__Exception__SyntaxError(v8__String__NewFromUtf8(isolate, message, 0, -1)));
  return NULL;
}

int bv8_module_instantiate(Handle module, Handle context, ResolveModuleCallback resolve,
                           ResolveModuleCallback resolve_source_or_null) {
  return module_instantiate(module, context, resolve,
                            resolve_source_or_null ? resolve_source_or_null : refuse_source);
}

/* The name of this function in rusty_v8 breaks its rule for names. */
bool v8__Context_IsCodeGenerationFromStringsAllowed(Handle);

bool bv8_context_allows_code_generation_from_strings(Handle context) {
  return v8__Context_IsCodeGenerationFromStringsAllowed(context);
}
