/* What our C files share. */
#ifndef BLOODY_V8_SHIM_H
#define BLOODY_V8_SHIM_H
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* A lock that one thread holds at a time. A thread must not take it twice. */
#ifdef _WIN32
typedef struct {
  void *word;
} Lock;
#define LOCK_INITIALIZER {NULL}
#else
#include <pthread.h>
typedef pthread_mutex_t Lock;
#define LOCK_INITIALIZER PTHREAD_MUTEX_INITIALIZER
#endif
void lock_init(Lock *);
void lock_destroy(Lock *);
void lock_acquire(Lock *);
void lock_release(Lock *);

typedef struct Isolate Isolate;
typedef struct Platform Platform;
/* Any `v8::Local<T>`, as the pointer that rusty_v8 passes. */
typedef const void *Handle;

/* Names that do not clash with others in the program. */
#define allocate bloody_v8_allocate
#define annex_of bloody_v8_annex_of
#define annex_release bloody_v8_annex_release
#define bytes_new bloody_v8_bytes_new
#define current_platform bloody_v8_current_platform
#define inspectors_close bloody_v8_inspectors_close
#define next_epoch bloody_v8_next_epoch
#define node_init bloody_v8_node_init
#define node_link bloody_v8_node_link
#define node_unlink bloody_v8_node_unlink
#define queues_close bloody_v8_queues_close
#define remote_close bloody_v8_remote_close
#define remote_new bloody_v8_remote_new
#define store_ref_from_unique bloody_v8_store_ref_from_unique
#define v8_release bloody_v8_release
#define v8_retain bloody_v8_retain

/* A `std::shared_ptr`. Its reference count is atomic. */
typedef struct {
  void *pointers[2];
} SharedPtr;

/* A `std::shared_ptr<v8::BackingStore>` on the C heap. */
typedef SharedPtr StoreRef;
typedef struct BackingStore BackingStore;
/* Takes a `std::unique_ptr`. Returns NULL for NULL. */
StoreRef *store_ref_from_unique(BackingStore *);

/* A copy of bytes whose length Blood cannot know in advance. `bv8_bytes_take` frees it. */
typedef struct {
  size_t length;
  uint8_t data[];
} Bytes;

Bytes *bytes_new(const void *data, size_t length);
/* Traps on failure. The memory is zero. */
void *allocate(size_t size);

/* What must act when its isolate goes away. Nodes form a circular list with the `Annex` as head. */
typedef struct Node {
  struct Node *previous, *next;
} Node;

void node_init(Node *);
void node_link(Node *head, Node *);
void node_unlink(Node *);

/* `v8::StartupData`. */
typedef struct {
  const char *data;
  int raw_size;
} StartupData;
typedef struct SnapshotCreator SnapshotCreator;
typedef void (*PromiseRejectCallback)(Handle promise, int event, Handle value);

/* What other threads use to reach an isolate. */
typedef struct Remote Remote;
Remote *remote_new(Isolate *);
/* Waits until no thread uses the isolate. */
void remote_close(Remote *);

/* Outlives its isolate for as long as a handle refers to it, so that releasing a handle after the
 * isolate is gone is harmless. An isolate and its handles stay on one thread. */
typedef struct {
  Isolate *isolate; /* NULL once disposed. */
  size_t handles;   /* Globals, weak handles, Wasm streams, inspectors and microtask queues. */
  Node weaks, streams, inspectors, queues;
  PromiseRejectCallback on_promise_reject;
  SnapshotCreator *creator; /* NULL unless this isolate makes a snapshot. */
  StartupData blob;         /* Owns `data`. */
  uint64_t *external_references;
  Remote *remote; /* NULL once the isolate is disposed. */
  uint64_t epoch; /* From `next_epoch`. */
} Annex;

Annex *annex_of(Isolate *);
void annex_release(Annex *);
/* Ends the inspectors and their sessions. Their handles stay, and are then useless. */
void inspectors_close(Annex *);
/* Lets go of the microtask queues. */
void queues_close(Annex *);

/* The platform of this process. */
Platform *current_platform(void);
/* Ends the process if V8 was disposed. */
void bv8_initialize(void);
/* Count the objects that need V8, besides those that belong to an isolate. */
void v8_retain(void);
void v8_release(void);
/* A larger number for each isolate. */
uint64_t next_epoch(void);

#endif
