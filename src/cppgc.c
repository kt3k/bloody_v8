/* Objects that V8's garbage collector for C++ manages (cppgc, also named Oilpan).
 *
 * rusty_v8 puts a Rust value behind a `RustObj` and asks it for its references. A Blood value cannot be
 * traced from C, so here each object has a fixed number of slots for references, next to one `uint64_t`
 * of user data and a fixed number of words that hold plain numbers. */
#include "shim.h"

typedef struct RustObj RustObj;
typedef struct Visitor Visitor;
typedef struct CppHeap CppHeap;
typedef struct Persistent Persistent;
typedef struct WeakPersistent WeakPersistent;
typedef void (*GuaranteedFinalizerCallback)(uint64_t data);

CppHeap *v8__Isolate__GetCppHeap(Isolate *);
RustObj *cppgc__make_garbage_collectable(CppHeap *, size_t additional_bytes, size_t alignment);
bool v8__Object__IsApiWrapper(Handle);
void v8__Object__Wrap(Isolate *, Handle wrapper, RustObj *, uint16_t tag);
RustObj *v8__Object__Unwrap(Isolate *, Handle wrapper, uint16_t tag);
void v8__TracedReference__CONSTRUCT(void *);
void v8__TracedReference__Reset(void *, Isolate *, Handle);
Handle v8__TracedReference__Get(void *, Isolate *);
void cppgc__Member__CONSTRUCT(void *, RustObj *);
void cppgc__Member__Assign(void *, RustObj *);
RustObj *cppgc__Member__Get(void *);
void cppgc__WeakMember__CONSTRUCT(void *, RustObj *);
void cppgc__WeakMember__Assign(void *, RustObj *);
RustObj *cppgc__WeakMember__Get(void *);
Persistent *cppgc__Persistent__CONSTRUCT(RustObj *);
void cppgc__Persistent__DESTRUCT(Persistent *);
RustObj *cppgc__Persistent__Get(Persistent *);
WeakPersistent *cppgc__WeakPersistent__CONSTRUCT(RustObj *);
void cppgc__WeakPersistent__DESTRUCT(WeakPersistent *);
RustObj *cppgc__WeakPersistent__Get(WeakPersistent *);
void cppgc__Visitor__Trace__Member(Visitor *, void *);
void cppgc__Visitor__Trace__WeakMember(Visitor *, void *);
void cppgc__Visitor__Trace__TracedReference(Visitor *, void *);

/* Large and aligned enough for a `v8::TracedReference`, `cppgc::Member` and `cppgc::WeakMember`. */
typedef uint64_t Slot;

/* A `RustObj`, which is only a pointer to its methods, and the memory behind it. */
typedef struct {
  void *methods;
  Isolate *isolate;
  const char *name;
  uint64_t data;
  GuaranteedFinalizerCallback drop;
  uint32_t references, members, weak_members, words;
  /* False until the slots are ready. V8 can trace the object before that, on another thread. */
  _Atomic bool ready;
  uint16_t tag;
  Slot slots[];
} Object;

static Slot *member_slots(Object *self) { return self->slots + self->references; }
static Slot *weak_member_slots(Object *self) { return member_slots(self) + self->members; }
/* The collector does not look at the words. */
static uint64_t *words_of(Object *self) { return weak_member_slots(self) + self->weak_members; }

/* These implement the methods of `RustObj`. */

void rusty_v8_RustObj_trace(const RustObj *object, Visitor *visitor) {
  Object *self = (Object *)object;
  if (!self->ready) return;
  for (uint32_t i = 0; i < self->references; i++) {
    cppgc__Visitor__Trace__TracedReference(visitor, &self->slots[i]);
  }
  for (uint32_t i = 0; i < self->members; i++) {
    cppgc__Visitor__Trace__Member(visitor, &member_slots(self)[i]);
  }
  for (uint32_t i = 0; i < self->weak_members; i++) {
    cppgc__Visitor__Trace__WeakMember(visitor, &weak_member_slots(self)[i]);
  }
}

const char *rusty_v8_RustObj_get_name(const RustObj *object) {
  const char *name = ((const Object *)object)->name;
  return name ? name : "Blood object";
}

/* The slots need no destructor: the collector forgets them with the object. */
void rusty_v8_RustObj_drop(RustObj *object) {
  const Object *self = (const Object *)object;
  if (self->drop) self->drop(self->data);
}

/* Heap snapshots keep the address of a name, so there is one copy of each that is never freed. */
typedef struct Name {
  struct Name *next;
  size_t length;
  char text[];
} Name;

static const char *intern(const char *text, size_t length) {
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  static Name *names;
  pthread_mutex_lock(&lock);
  Name *name = names;
  while (name && !(name->length == length && !memcmp(name->text, text, length))) name = name->next;
  if (!name) {
    name = allocate(sizeof(Name) + length + 1);
    name->length = length;
    if (length) memcpy(name->text, text, length);
    name->next = names;
    names = name;
  }
  pthread_mutex_unlock(&lock);
  return name->text;
}

/* `drop_or_null` gets `user_data` when the collector frees the object. */
Persistent *bv8_gc_new(Isolate *isolate, const char *name, size_t length, uint64_t user_data,
                       GuaranteedFinalizerCallback drop_or_null, uint32_t tag, uint32_t references,
                       uint32_t members, uint32_t weak_members, uint32_t words) {
  size_t count = (size_t)references + members + weak_members + words;
  const char *interned = intern(name, length);
  size_t size = sizeof(Object) + count * sizeof(Slot);
  Object *self = (Object *)cppgc__make_garbage_collectable(v8__Isolate__GetCppHeap(isolate),
                                                           size - sizeof(void *), _Alignof(Object));
  self->isolate = isolate;
  self->name = interned;
  self->data = user_data;
  self->drop = drop_or_null;
  self->tag = (uint16_t)tag;
  self->references = references;
  self->members = members;
  self->weak_members = weak_members;
  self->words = words;
  for (uint32_t i = 0; i < references; i++) v8__TracedReference__CONSTRUCT(&self->slots[i]);
  for (uint32_t i = 0; i < members; i++) cppgc__Member__CONSTRUCT(&member_slots(self)[i], NULL);
  for (uint32_t i = 0; i < weak_members; i++) {
    cppgc__WeakMember__CONSTRUCT(&weak_member_slots(self)[i], NULL);
  }
  for (uint32_t i = 0; i < words; i++) words_of(self)[i] = 0;
  self->ready = true;
  return cppgc__Persistent__CONSTRUCT((RustObj *)self);
}

/* Traps if the isolate is gone. */
static Object *object_of(Persistent *persistent) {
  Object *self = (Object *)cppgc__Persistent__Get(persistent);
  if (!self) abort();
  return self;
}

/* Also traps if the object is in another isolate: then V8 could not trace a reference to it. */
static Object *object_in(Isolate *isolate, Persistent *persistent) {
  Object *self = object_of(persistent);
  if (self->isolate != isolate) abort();
  return self;
}

static Persistent *persistent_or_null(RustObj *object) {
  return object ? cppgc__Persistent__CONSTRUCT(object) : NULL;
}

bool bv8_gc_is_alive(Persistent *self) { return cppgc__Persistent__Get(self); }
Persistent *bv8_gc_share(Persistent *self) {
  return cppgc__Persistent__CONSTRUCT((RustObj *)object_of(self));
}
void bv8_gc_release(Persistent *self) { cppgc__Persistent__DESTRUCT(self); }
bool bv8_gc_is_same(Persistent *self, Persistent *other) { return object_of(self) == object_of(other); }
uint64_t bv8_gc_data(Persistent *self) { return object_of(self)->data; }
uint32_t bv8_gc_tag(Persistent *self) { return object_of(self)->tag; }

WeakPersistent *bv8_gc_downgrade(Persistent *self) {
  return cppgc__WeakPersistent__CONSTRUCT((RustObj *)object_of(self));
}
/* Returns NULL if the object is gone. */
Persistent *bv8_gc_upgrade(WeakPersistent *self) {
  return persistent_or_null(cppgc__WeakPersistent__Get(self));
}
void bv8_gc_weak_release(WeakPersistent *self) { cppgc__WeakPersistent__DESTRUCT(self); }

static uint64_t *word(Object *self, uint32_t index) {
  if (index >= self->words) abort();
  return &words_of(self)[index];
}

uint64_t bv8_gc_get_word(Persistent *self, uint32_t index) { return *word(object_of(self), index); }
void bv8_gc_set_word(Persistent *self, uint32_t index, uint64_t value) {
  *word(object_of(self), index) = value;
}

static Slot *slot(Slot *slots, uint32_t count, uint32_t index) {
  if (index >= count) abort();
  return &slots[index];
}

void bv8_gc_set_reference(Persistent *self, Isolate *isolate, uint32_t index, Handle value_or_null) {
  Object *object = object_in(isolate, self);
  v8__TracedReference__Reset(slot(object->slots, object->references, index), isolate, value_or_null);
}

/* Returns NULL if the slot is empty. */
Handle bv8_gc_get_reference(Persistent *self, Isolate *isolate, uint32_t index) {
  Object *object = object_in(isolate, self);
  return v8__TracedReference__Get(slot(object->slots, object->references, index), isolate);
}

void bv8_gc_set_member(Persistent *self, uint32_t index, Persistent *other_or_null) {
  Object *object = object_of(self);
  cppgc__Member__Assign(slot(member_slots(object), object->members, index),
                        other_or_null ? (RustObj *)object_in(object->isolate, other_or_null) : NULL);
}

Persistent *bv8_gc_get_member(Persistent *self, uint32_t index) {
  Object *object = object_of(self);
  return persistent_or_null(
      cppgc__Member__Get(slot(member_slots(object), object->members, index)));
}

void bv8_gc_set_weak_member(Persistent *self, uint32_t index, Persistent *other_or_null) {
  Object *object = object_of(self);
  cppgc__WeakMember__Assign(slot(weak_member_slots(object), object->weak_members, index),
                            other_or_null ? (RustObj *)object_in(object->isolate, other_or_null) : NULL);
}

Persistent *bv8_gc_get_weak_member(Persistent *self, uint32_t index) {
  Object *object = object_of(self);
  return persistent_or_null(
      cppgc__WeakMember__Get(slot(weak_member_slots(object), object->weak_members, index)));
}

/* V8 needs a tag, but can only check it with the sandbox. So all objects have this one, and
 * `Object.tag` is ours. */
enum { POINTER_TAG = 1 };

void bv8_gc_wrap(Isolate *isolate, Handle wrapper, Persistent *persistent) {
  v8__Object__Wrap(isolate, wrapper, (RustObj *)object_in(isolate, persistent), POINTER_TAG);
}

/* Returns NULL if `wrapper` has no object, or one with another tag. */
static Object *behind(Isolate *isolate, Handle wrapper, uint32_t tag) {
  if (!v8__Object__IsApiWrapper(wrapper)) return NULL;
  Object *self = (Object *)v8__Object__Unwrap(isolate, wrapper, POINTER_TAG);
  return self && self->tag == tag ? self : NULL;
}

Persistent *bv8_gc_unwrap(Isolate *isolate, Handle wrapper, uint32_t tag) {
  return persistent_or_null((RustObj *)behind(isolate, wrapper, tag));
}

/* These need no `Persistent`, because the handle keeps the wrapper and so the object alive. They return
 * false where `bv8_gc_unwrap` returns NULL. */
bool bv8_gc_wrapper_get_word(Isolate *isolate, Handle wrapper, uint32_t tag, uint32_t index, uint64_t *out) {
  Object *self = behind(isolate, wrapper, tag);
  if (self) *out = *word(self, index);
  return self;
}
bool bv8_gc_wrapper_set_word(Isolate *isolate, Handle wrapper, uint32_t tag, uint32_t index, uint64_t value) {
  Object *self = behind(isolate, wrapper, tag);
  if (self) *word(self, index) = value;
  return self;
}
