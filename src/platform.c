/* The life of V8 in this process, and the platform that runs its tasks. */
#include <stdatomic.h>
#include <stdio.h>

#include "shim.h"

typedef struct V8Task V8Task;
typedef struct V8IdleTask V8IdleTask;

const char *v8__V8__GetVersion(void);
void v8__V8__SetFlagsFromString(const char *flags, size_t length);
void v8__V8__SetFlagsFromCommandLine(int *count, char **arguments, const char *usage);
void v8__V8__SetFatalErrorHandler(void (*)(const char *file, int line, const char *message));
void v8__V8__InitializePlatform(Platform *);
void v8__V8__Initialize(void);
bool v8__V8__Dispose(void);
void v8__V8__DisposePlatform(void);
Platform *v8__Platform__NewDefaultPlatform(int threads, bool idle_tasks);
Platform *v8__Platform__NewUnprotectedDefaultPlatform(int threads, bool idle_tasks);
Platform *v8__Platform__NewSingleThreadedDefaultPlatform(bool idle_tasks);
Platform *v8__Platform__NewCustomPlatform(int threads, bool idle_tasks, bool unprotected,
                                          bool wrap_page_allocator, void *context);
void v8__Platform__DELETE(Platform *);
bool v8__Platform__PumpMessageLoop(Platform *, Isolate *, bool wait);
void v8__Platform__RunIdleTasks(Platform *, Isolate *, double seconds);
void v8__Task__Run(V8Task *);
void v8__Task__DELETE(V8Task *);
void v8__IdleTask__Run(V8IdleTask *, double deadline);
void v8__IdleTask__DELETE(V8IdleTask *);

/* --- The life of V8 ----------------------------------------------------------------------- */

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static enum { NEW, INITIALIZED, DISPOSED, PLATFORM_DISPOSED } state;
static Platform *platform;
/* How many isolates and other objects that need V8 exist. */
static atomic_size_t users;

Platform *current_platform(void) { return platform; }

void v8_retain(void) { atomic_fetch_add(&users, 1); }

void v8_release(void) { atomic_fetch_sub(&users, 1); }

static void fail(const char *message) {
  fprintf(stderr, "bloody_v8: %s\n", message);
  abort();
}

void bv8_initialize(void) {
  pthread_mutex_lock(&lock);
  if (state > INITIALIZED) fail("V8 was disposed, which is final");
  if (state == NEW) {
    /* Unprotected: Blood threads that create isolates need not descend from this one. */
    if (!platform) platform = v8__Platform__NewUnprotectedDefaultPlatform(0, false);
    v8__V8__InitializePlatform(platform);
    v8__V8__Initialize();
    state = INITIALIZED;
  }
  pthread_mutex_unlock(&lock);
}

/* Takes `next`. Returns false if V8 already has a platform. */
bool bv8_initialize_platform(Platform *next) {
  pthread_mutex_lock(&lock);
  bool ok = !platform && state == NEW;
  if (ok) platform = next;
  pthread_mutex_unlock(&lock);
  if (!ok) v8__Platform__DELETE(next);
  return ok;
}

/* Returns false if something still needs V8. */
bool bv8_dispose(void) {
  pthread_mutex_lock(&lock);
  bool ok = state == INITIALIZED && !atomic_load(&users);
  if (ok) {
    v8__V8__Dispose();
    state = DISPOSED;
  }
  pthread_mutex_unlock(&lock);
  return ok;
}

/* Returns false if V8 was not disposed. */
bool bv8_dispose_platform(void) {
  pthread_mutex_lock(&lock);
  bool ok = state == DISPOSED;
  if (ok) {
    v8__V8__DisposePlatform();
    v8__Platform__DELETE(platform);
    platform = NULL;
    state = PLATFORM_DISPOSED;
  }
  pthread_mutex_unlock(&lock);
  return ok;
}

/* Returns false once V8 is initialized, because V8 freezes its flags then. */
bool bv8_set_flags(const char *flags, size_t length) {
  pthread_mutex_lock(&lock);
  bool ok = state == NEW;
  if (ok) v8__V8__SetFlagsFromString(flags, length);
  pthread_mutex_unlock(&lock);
  return ok;
}

/* Each argument in `arguments` ends with a zero, and so do those in the result, which are the ones
 * that V8 does not know. Returns NULL once V8 is initialized. */
Bytes *bv8_set_flags_from_command_line(const char *arguments, size_t length) {
  char *copy = allocate(length + 1), *kept = allocate(length + 1);
  memcpy(copy, arguments, length);
  int count = 0;
  for (size_t i = 0; i < length; i++) count += !copy[i];
  char **list = allocate(((size_t)count + 1) * sizeof(char *));
  char *next = copy;
  for (int i = 0; i < count; i++, next += strlen(next) + 1) list[i] = next;
  pthread_mutex_lock(&lock);
  bool ok = state == NEW;
  if (ok) v8__V8__SetFlagsFromCommandLine(&count, list, NULL);
  pthread_mutex_unlock(&lock);
  size_t used = 0;
  for (int i = 0; ok && i < count; i++) {
    size_t size = strlen(list[i]) + 1;
    memcpy(kept + used, list[i], size);
    used += size;
  }
  Bytes *bytes = ok ? bytes_new(kept, used) : NULL;
  free(list);
  free(kept);
  free(copy);
  return bytes;
}

typedef void (*FatalErrorCallback)(const char *file, size_t file_length, int line,
                                   const char *message, size_t message_length);

static _Atomic(FatalErrorCallback) fatal_error_callback;

static void on_fatal_error(const char *file, int line, const char *message) {
  if (!file) file = "";
  if (!message) message = "";
  atomic_load(&fatal_error_callback)(file, strlen(file), line, message, strlen(message));
}

void bv8_set_fatal_error_handler(FatalErrorCallback callback) {
  atomic_store(&fatal_error_callback, callback);
  v8__V8__SetFatalErrorHandler(on_fatal_error);
}

size_t bv8_version(char *out, size_t capacity) {
  const char *version = v8__V8__GetVersion();
  size_t length = strlen(version);
  if (length > capacity) length = capacity;
  memcpy(out, version, length);
  return length;
}

bool bv8_pump_message_loop(Isolate *isolate) {
  return v8__Platform__PumpMessageLoop(platform, isolate, false);
}

void bv8_run_idle_tasks(Isolate *isolate, double seconds) {
  v8__Platform__RunIdleTasks(platform, isolate, seconds);
}

/* --- Platforms ---------------------------------------------------------------------------- */

/* Counts the isolates, so that a task of a dead one cannot pass for one of its successor at the same
 * address. */
static atomic_uint_least64_t epoch;

uint64_t next_epoch(void) { return atomic_fetch_add(&epoch, 1) + 1; }

typedef struct Task {
  V8Task *task; /* One of these two is NULL. */
  V8IdleTask *idle;
  Isolate *isolate;
  uint64_t epoch;
} Task;

static int thread_count(uint32_t threads) { return threads > 16 ? 16 : (int)threads; }

Platform *bv8_platform_new(uint32_t threads, bool idle_tasks, bool unprotected) {
  return (unprotected ? v8__Platform__NewUnprotectedDefaultPlatform
                      : v8__Platform__NewDefaultPlatform)(thread_count(threads), idle_tasks);
}

Platform *bv8_platform_new_single_threaded(bool idle_tasks) {
  return v8__Platform__NewSingleThreadedDefaultPlatform(idle_tasks);
}

void bv8_platform_delete(Platform *self) { v8__Platform__DELETE(self); }

typedef void (*PostTaskCallback)(uint64_t data, uint64_t isolate, Task *);
typedef void (*PostDelayedTaskCallback)(uint64_t data, uint64_t isolate, Task *, double delay);
typedef void (*GuaranteedFinalizerCallback)(uint64_t data);
typedef bool (*AllocatePagesCallback)(uint64_t data, uint64_t length, uint64_t alignment, int);
typedef void (*PagesAllocatedCallback)(uint64_t data, uint64_t address, uint64_t length, int);
typedef void (*FreePagesCallback)(uint64_t data, uint64_t address, uint64_t length);
typedef void (*ReleasePagesCallback)(uint64_t data, uint64_t address, uint64_t length,
                                     uint64_t new_length);
typedef bool (*SetPermissionsCallback)(uint64_t data, uint64_t address, uint64_t length, int);

typedef struct {
  PostTaskCallback post, post_non_nestable, post_idle;
  PostDelayedTaskCallback post_delayed, post_non_nestable_delayed;
  GuaranteedFinalizerCallback drop;
  AllocatePagesCallback allocate_pages;
  PagesAllocatedCallback pages_allocated;
  FreePagesCallback free_pages, decommit_pages;
  ReleasePagesCallback release_pages;
  SetPermissionsCallback set_permissions, recommit_pages;
  uint64_t data;
} CustomPlatform;

Platform *bv8_platform_new_custom(
    uint32_t threads, bool idle_tasks, bool unprotected, PostTaskCallback post,
    PostTaskCallback post_non_nestable_or_null, PostDelayedTaskCallback post_delayed,
    PostDelayedTaskCallback post_non_nestable_delayed_or_null, PostTaskCallback post_idle_or_null,
    GuaranteedFinalizerCallback drop_or_null, AllocatePagesCallback allocate_pages_or_null,
    PagesAllocatedCallback pages_allocated_or_null, FreePagesCallback free_pages_or_null,
    ReleasePagesCallback release_pages_or_null, SetPermissionsCallback set_permissions_or_null,
    SetPermissionsCallback recommit_pages_or_null, FreePagesCallback decommit_pages_or_null,
    uint64_t user_data) {
  CustomPlatform *self = allocate(sizeof(CustomPlatform));
  *self = (CustomPlatform){
      .post = post,
      .post_non_nestable = post_non_nestable_or_null ? post_non_nestable_or_null : post,
      .post_delayed = post_delayed,
      .post_non_nestable_delayed =
          post_non_nestable_delayed_or_null ? post_non_nestable_delayed_or_null : post_delayed,
      .post_idle = post_idle_or_null,
      .drop = drop_or_null,
      .allocate_pages = allocate_pages_or_null,
      .pages_allocated = pages_allocated_or_null,
      .free_pages = free_pages_or_null,
      .release_pages = release_pages_or_null,
      .set_permissions = set_permissions_or_null,
      .recommit_pages = recommit_pages_or_null,
      .decommit_pages = decommit_pages_or_null,
      .data = user_data,
  };
  bool wrap = self->allocate_pages || self->pages_allocated || self->free_pages ||
              self->release_pages || self->set_permissions || self->recommit_pages ||
              self->decommit_pages;
  return v8__Platform__NewCustomPlatform((int)threads, idle_tasks, unprotected, wrap, self);
}

static Task *task_new(Isolate *isolate, V8Task *task, V8IdleTask *idle) {
  Task *self = allocate(sizeof(Task));
  *self = (Task){task, idle, isolate, atomic_load(&epoch)};
  return self;
}

void bv8_task_delete(Task *self) {
  if (self->task) v8__Task__DELETE(self->task);
  if (self->idle) v8__IdleTask__DELETE(self->idle);
  free(self);
}

/* Returns false if the task is not for `isolate`. Always ends the task. */
bool bv8_task_run(Task *self, Isolate *isolate, double deadline) {
  bool ok = self->isolate == isolate && self->epoch >= annex_of(isolate)->epoch;
  if (ok && self->task) v8__Task__Run(self->task);
  if (ok && self->idle) v8__IdleTask__Run(self->idle, deadline);
  bv8_task_delete(self);
  return ok;
}

/* The methods of the C++ classes. V8 calls them from any thread. */

void v8__Platform__CustomPlatform__BASE__PostTask(void *context, void *isolate, V8Task *task) {
  CustomPlatform *self = context;
  self->post(self->data, (uintptr_t)isolate, task_new(isolate, task, NULL));
}

void v8__Platform__CustomPlatform__BASE__PostNonNestableTask(void *context, void *isolate,
                                                             V8Task *task) {
  CustomPlatform *self = context;
  self->post_non_nestable(self->data, (uintptr_t)isolate, task_new(isolate, task, NULL));
}

void v8__Platform__CustomPlatform__BASE__PostDelayedTask(void *context, void *isolate, V8Task *task,
                                                         double delay) {
  CustomPlatform *self = context;
  self->post_delayed(self->data, (uintptr_t)isolate, task_new(isolate, task, NULL), delay);
}

void v8__Platform__CustomPlatform__BASE__PostNonNestableDelayedTask(void *context, void *isolate,
                                                                    V8Task *task, double delay) {
  CustomPlatform *self = context;
  self->post_non_nestable_delayed(self->data, (uintptr_t)isolate, task_new(isolate, task, NULL),
                                  delay);
}

void v8__Platform__CustomPlatform__BASE__PostIdleTask(void *context, void *isolate,
                                                      V8IdleTask *task) {
  CustomPlatform *self = context;
  Task *idle = task_new(isolate, NULL, task);
  if (self->post_idle) self->post_idle(self->data, (uintptr_t)isolate, idle);
  else bv8_task_delete(idle);
}

void v8__Platform__CustomPlatform__BASE__DROP(void *context) {
  CustomPlatform *self = context;
  if (self->drop) self->drop(self->data);
  free(self);
}

bool v8__Platform__CustomPlatform__BASE__OnAllocatePages(void *context, size_t length,
                                                         size_t alignment, int permissions) {
  CustomPlatform *self = context;
  return !self->allocate_pages ||
         self->allocate_pages(self->data, length, alignment, permissions);
}

void v8__Platform__CustomPlatform__BASE__OnPagesAllocated(void *context, void *address,
                                                          size_t length, int permissions) {
  CustomPlatform *self = context;
  if (!self->pages_allocated) return;
  self->pages_allocated(self->data, (uintptr_t)address, length, permissions);
}

void v8__Platform__CustomPlatform__BASE__OnFreePages(void *context, void *address, size_t length) {
  CustomPlatform *self = context;
  if (self->free_pages) self->free_pages(self->data, (uintptr_t)address, length);
}

void v8__Platform__CustomPlatform__BASE__OnReleasePages(void *context, void *address, size_t length,
                                                        size_t new_length) {
  CustomPlatform *self = context;
  if (!self->release_pages) return;
  self->release_pages(self->data, (uintptr_t)address, length, new_length);
}

bool v8__Platform__CustomPlatform__BASE__OnSetPermissions(void *context, void *address,
                                                          size_t length, int permissions) {
  CustomPlatform *self = context;
  return !self->set_permissions ||
         self->set_permissions(self->data, (uintptr_t)address, length, permissions);
}

bool v8__Platform__CustomPlatform__BASE__OnRecommitPages(void *context, void *address, size_t length,
                                                         int permissions) {
  CustomPlatform *self = context;
  return !self->recommit_pages ||
         self->recommit_pages(self->data, (uintptr_t)address, length, permissions);
}

void v8__Platform__CustomPlatform__BASE__OnDecommitPages(void *context, void *address,
                                                         size_t length) {
  CustomPlatform *self = context;
  if (self->decommit_pages) self->decommit_pages(self->data, (uintptr_t)address, length);
}
