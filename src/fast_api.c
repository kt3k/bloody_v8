/* Fast API calls: optimized JavaScript calls a C function directly, without a callback. */
#include "shim.h"

/* `v8::CTypeInfo`. */
typedef struct {
  uint8_t type, flags;
} CTypeInfo;

/* `v8::CFunctionInfo`. */
typedef struct {
  CTypeInfo return_info;
  uint8_t int64_representation;
  uint32_t argument_count;
  const CTypeInfo *argument_infos;
} CFunctionInfo;

/* `v8::CFunction`. */
typedef struct {
  const void *address;
  const CFunctionInfo *type_info;
} CFunction;

typedef struct Signature {
  struct Signature *next;
  CFunctionInfo info;
  CTypeInfo arguments[];
} Signature;

typedef struct Overloads {
  struct Overloads *next;
  size_t count;
  CFunction functions[];
} Overloads;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Signature *signatures;
static Overloads *all_overloads;

/* `types` has a type and flags for the result, and then for each argument.
 *
 * Templates and compiled code refer to the result, so it is never freed. There is one for each
 * distinct signature. */
uint64_t bv8_fast_type_info(const uint8_t *types, size_t length, bool bigint) {
  const CTypeInfo *infos = (const CTypeInfo *)types;
  uint32_t count = (uint32_t)(length / sizeof(CTypeInfo)) - 1;
  size_t size = count * sizeof(CTypeInfo);
  pthread_mutex_lock(&lock);
  Signature *self = signatures;
  while (self && !(self->info.argument_count == count && self->info.int64_representation == bigint &&
                   !memcmp(&self->info.return_info, infos, sizeof(CTypeInfo)) &&
                   !memcmp(self->arguments, infos + 1, size))) {
    self = self->next;
  }
  if (!self) {
    self = allocate(sizeof(Signature) + size);
    memcpy(self->arguments, infos + 1, size);
    self->info = (CFunctionInfo){infos[0], bigint, count, self->arguments};
    self->next = signatures;
    signatures = self;
  }
  pthread_mutex_unlock(&lock);
  return (uintptr_t)&self->info;
}

/* `pairs` has an address and a type info for each function.
 *
 * A template stores the address of each `CFunction`, so these are never freed either. */
uint64_t bv8_fast_overloads(const uint64_t *pairs, size_t length) {
  _Static_assert(sizeof(CFunction) == 2 * sizeof(uint64_t), "`v8::CFunction` has two pointers");
  size_t count = length / 2, size = count * sizeof(CFunction);
  pthread_mutex_lock(&lock);
  Overloads *self = all_overloads;
  while (self && !(self->count == count && !memcmp(self->functions, pairs, size))) self = self->next;
  if (!self) {
    self = allocate(sizeof(Overloads) + size);
    self->count = count;
    if (size) memcpy(self->functions, pairs, size);
    self->next = all_overloads;
    all_overloads = self;
  }
  pthread_mutex_unlock(&lock);
  return (uintptr_t)self->functions;
}

typedef void (*FunctionCallback)(const void *info);
Handle v8__FunctionTemplate__New(Isolate *, FunctionCallback, Handle data, Handle signature, int length,
                                 int constructor_behavior, int side_effect, const CFunction *, size_t);

/* `overloads` comes from `bv8_fast_overloads`. */
Handle bv8_function_template_new_fast(Isolate *isolate, FunctionCallback callback, Handle data_or_null,
                                      Handle signature_or_null, int arity, int side_effect,
                                      uint64_t overloads, size_t count) {
  const int throw_on_new = 0;
  return v8__FunctionTemplate__New(isolate, callback, data_or_null, signature_or_null, arity,
                                   throw_on_new, side_effect, (const CFunction *)(uintptr_t)overloads,
                                   count);
}

/* `v8::FastOneByteString`. */
typedef struct {
  const char *data;
  uint32_t length;
} FastOneByteString;

size_t bv8_fast_string_length(const FastOneByteString *self) { return self->length; }

size_t bv8_fast_string_read(const FastOneByteString *self, uint8_t *out, size_t length) {
  if (length > self->length) length = self->length;
  if (length) memcpy(out, self->data, length);
  return length;
}

/* `v8::FastApiCallbackOptions`. */
typedef struct {
  Isolate *isolate;
  Handle data;
} FastApiCallbackOptions;

Handle bv8_fast_options_data(const FastApiCallbackOptions *self) { return self->data; }
