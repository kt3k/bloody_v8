/* Strings in other encodings, strings outside V8's heap, and the parts of simdutf and ICU that
 * embedders need. */
#include <limits.h>

#include "shim.h"

enum { MAX_STRING_LENGTH = 536870888 };

Handle v8__String__Empty(Isolate *);
int v8__String__Length(Handle);
Handle v8__String__NewFromUtf8(Isolate *, const char *, int type, int length);
Handle v8__String__NewFromOneByte(Isolate *, const uint8_t *, int type, int length);
Handle v8__String__NewFromTwoByte(Isolate *, const uint16_t *, int type, int length);
void v8__String__Write_v2(Handle, Isolate *, uint32_t offset, uint32_t length, uint16_t *, int flags);
void v8__String__WriteOneByte_v2(Handle, Isolate *, uint32_t offset, uint32_t length, uint8_t *,
                                 int flags);
Handle v8__String__NewExternalOneByte(Isolate *, char *, size_t, void (*)(char *, size_t));
Handle v8__String__NewExternalTwoByte(Isolate *, uint16_t *, size_t, void (*)(uint16_t *, size_t));
Handle v8__String__NewExternalOneByteConst(Isolate *, void *resource);

/* `v8::String::ValueView`. V8's public header fixes the layout of the members that we read. The size
 * is rusty_v8's `v8__String__ValueView_SIZE`; check it when you update V8. */
typedef struct {
  Handle flat;
  const void *data;
  uint32_t length;
  bool is_one_byte;
  uint64_t no_gc; /* V8's own. */
} ValueView;
_Static_assert(sizeof(ValueView) == 32, "layout of v8::String::ValueView");

void v8__String__ValueView__CONSTRUCT(ValueView *, Isolate *, Handle);
void v8__String__ValueView__DESTRUCT(ValueView *);

/* --- Strings ------------------------------------------------------------------------------ */

void bv8_value_view_construct(ValueView *self, Isolate *isolate, Handle string) {
  v8__String__ValueView__CONSTRUCT(self, isolate, string);
}

void bv8_value_view_destruct(ValueView *self) { v8__String__ValueView__DESTRUCT(self); }

void bv8_value_view_copy_one_byte(const ValueView *self, uint8_t *out, size_t length) {
  if (!self->is_one_byte || length != self->length) abort();
  if (length) memcpy(out, self->data, length);
}

void bv8_value_view_copy_two_byte(const ValueView *self, uint16_t *out, size_t length) {
  if (self->is_one_byte || length != self->length) abort();
  if (length) memcpy(out, self->data, length * sizeof *out);
}

Handle bv8_string_new_from_utf8(Isolate *isolate, const uint8_t *text, size_t length, int new_type) {
  if (length > INT_MAX) return NULL;
  if (!length) return v8__String__Empty(isolate);
  return v8__String__NewFromUtf8(isolate, (const char *)text, new_type, (int)length);
}

Handle bv8_string_new_from_one_byte(Isolate *isolate, const uint8_t *units, size_t length,
                                    int new_type) {
  if (length > MAX_STRING_LENGTH) return NULL;
  if (!length) return v8__String__Empty(isolate);
  return v8__String__NewFromOneByte(isolate, units, new_type, (int)length);
}

Handle bv8_string_new_from_two_byte(Isolate *isolate, const uint16_t *units, size_t length,
                                    int new_type) {
  if (length > MAX_STRING_LENGTH) return NULL;
  if (!length) return v8__String__Empty(isolate);
  return v8__String__NewFromTwoByte(isolate, units, new_type, (int)length);
}

static uint32_t count_from(Handle string, uint64_t offset, size_t capacity) {
  size_t length = (size_t)v8__String__Length(string);
  if (offset >= length) return 0;
  return (uint32_t)(length - offset < capacity ? length - offset : capacity);
}

/* These two return how many units they wrote. */

size_t bv8_string_write(Handle string, Isolate *isolate, uint64_t offset, uint16_t *out,
                        size_t capacity) {
  uint32_t count = count_from(string, offset, capacity);
  if (count) v8__String__Write_v2(string, isolate, (uint32_t)offset, count, out, 0);
  return count;
}

size_t bv8_string_write_one_byte(Handle string, Isolate *isolate, uint64_t offset, uint8_t *out,
                                 size_t capacity) {
  uint32_t count = count_from(string, offset, capacity);
  if (count) v8__String__WriteOneByte_v2(string, isolate, (uint32_t)offset, count, out, 0);
  return count;
}

size_t v8__String__WriteUtf8_v2(Handle, Isolate *, char *, size_t capacity, int flags,
                                size_t *processed);

size_t bv8_string_write_utf8(Handle string, Isolate *isolate, uint8_t *out, size_t capacity,
                             uint64_t *processed) {
  enum { REPLACE_INVALID_UTF8 = 2 };
  size_t count = 0;
  size_t written = v8__String__WriteUtf8_v2(string, isolate, (char *)out, capacity,
                                            REPLACE_INVALID_UTF8, &count);
  *processed = count;
  return written;
}

static void free_one_byte(char *data, size_t length) {
  (void)length;
  free(data);
}

static void free_two_byte(uint16_t *data, size_t length) {
  (void)length;
  free(data);
}

/* V8 takes no external string that is empty. */

Handle bv8_string_new_external_one_byte(Isolate *isolate, const uint8_t *units, size_t length) {
  if (length > MAX_STRING_LENGTH) return NULL;
  if (!length) return v8__String__Empty(isolate);
  char *copy = allocate(length);
  memcpy(copy, units, length);
  return v8__String__NewExternalOneByte(isolate, copy, length, free_one_byte);
}

Handle bv8_string_new_external_two_byte(Isolate *isolate, const uint16_t *units, size_t length) {
  if (length > MAX_STRING_LENGTH) return NULL;
  if (!length) return v8__String__Empty(isolate);
  uint16_t *copy = allocate(length * sizeof(uint16_t));
  memcpy(copy, units, length * sizeof(uint16_t));
  return v8__String__NewExternalTwoByte(isolate, copy, length, free_two_byte);
}

/* A `v8::String::ExternalOneByteStringResource` whose methods are in C, like `OneByteConst` in
 * rusty_v8's `string.rs`. It is never freed, and a snapshot can refer to it by its address. */
typedef struct {
  const void *methods;
  const char *data;
  size_t length;
} ConstString;

static void const_nothing(const ConstString *self) { (void)self; }
static bool const_is_cacheable(const ConstString *self) { return (void)self, true; }
static void const_unaccount(const ConstString *self, Isolate *isolate) { (void)self, (void)isolate; }
static size_t const_memory(const ConstString *self) { return (void)self, SIZE_MAX; }
static void const_shared_memory(const ConstString *self, void *recorder) {
  (void)self, (void)recorder;
}
static const char *const_data(const ConstString *self) { return self->data; }
static size_t const_length(const ConstString *self) { return self->length; }

/* In the order of the C++ classes. An object points past `type_info`. Only MSVC's classes have a single
 * entry for the destructor. */
static const struct {
  const void *type_info;
  void (*destructor)(const ConstString *);
#ifndef _WIN32
  void (*deleting_destructor)(const ConstString *);
#endif
  bool (*is_cacheable)(const ConstString *);
  void (*unaccount)(const ConstString *, Isolate *);
  size_t (*estimate_memory_usage)(const ConstString *);
  void (*estimate_shared_memory_usage)(const ConstString *, void *);
  void (*dispose)(const ConstString *), (*lock)(const ConstString *), (*unlock)(const ConstString *);
  const char *(*data)(const ConstString *);
  size_t (*length)(const ConstString *);
} const_methods = {
    .destructor = const_nothing,
#ifndef _WIN32
    .deleting_destructor = const_nothing,
#endif
    .is_cacheable = const_is_cacheable,
    .unaccount = const_unaccount,
    .estimate_memory_usage = const_memory,
    .estimate_shared_memory_usage = const_shared_memory,
    .dispose = const_nothing,
    .lock = const_nothing,
    .unlock = const_nothing,
    .data = const_data,
    .length = const_length,
};

uint64_t bv8_const_string_new(const uint8_t *units, size_t length) {
  if (length > MAX_STRING_LENGTH) abort();
  ConstString *self = allocate(sizeof(ConstString));
  char *copy = allocate(length + 1);
  if (length) memcpy(copy, units, length);
  *self = (ConstString){&const_methods.destructor, copy, length};
  return (uintptr_t)self;
}

Handle bv8_const_string_get(Isolate *isolate, uint64_t string) {
  ConstString *self = (ConstString *)(uintptr_t)string;
  return self->length ? v8__String__NewExternalOneByteConst(isolate, self) : v8__String__Empty(isolate);
}

/* --- simdutf ------------------------------------------------------------------------------ */

typedef struct {
  int error;
  size_t count;
} Utf8Result;

bool simdutf__validate_utf8(const char *, size_t);
bool simdutf__validate_ascii(const char *, size_t);
size_t simdutf__utf8_length_from_latin1(const char *, size_t);
size_t simdutf__convert_latin1_to_utf8(const char *, size_t, char *out);
size_t simdutf__latin1_length_from_utf8(const char *, size_t);
size_t simdutf__convert_utf8_to_latin1(const char *, size_t, char *out);
size_t simdutf__maximal_binary_length_from_base64(const char *, size_t);
Utf8Result simdutf__base64_to_binary(const char *, size_t, char *out, uint64_t options, uint64_t last);
size_t simdutf__base64_length_from_binary(size_t length, uint64_t options);
size_t simdutf__binary_to_base64(const char *, size_t, char *out, uint64_t options);

bool bv8_validate_utf8(const uint8_t *input, size_t length) {
  return simdutf__validate_utf8((const char *)input, length);
}

bool bv8_validate_ascii(const uint8_t *input, size_t length) {
  return simdutf__validate_ascii((const char *)input, length);
}

size_t bv8_utf8_length_from_latin1(const uint8_t *input, size_t length) {
  return simdutf__utf8_length_from_latin1((const char *)input, length);
}

size_t bv8_latin1_to_utf8(const uint8_t *input, size_t length, uint8_t *out, size_t capacity) {
  if (capacity < bv8_utf8_length_from_latin1(input, length)) abort();
  return simdutf__convert_latin1_to_utf8((const char *)input, length, (char *)out);
}

/* Returns 0 for what Latin-1 cannot hold, or if `input` is not UTF-8. */
size_t bv8_utf8_to_latin1(const uint8_t *input, size_t length, uint8_t *out, size_t capacity) {
  if (capacity < length) abort();
  return simdutf__convert_utf8_to_latin1((const char *)input, length, (char *)out);
}

size_t bv8_maximal_binary_length_from_base64(const uint8_t *input, size_t length) {
  return simdutf__maximal_binary_length_from_base64((const char *)input, length);
}

/* Returns the error. `count` gets the length of the output, or where the error is. */
int bv8_base64_to_binary(const uint8_t *input, size_t length, uint8_t *out, size_t capacity,
                         uint64_t options, uint64_t last_chunk, uint64_t *count) {
  if (capacity < bv8_maximal_binary_length_from_base64(input, length)) abort();
  Utf8Result result = simdutf__base64_to_binary((const char *)input, length, (char *)out, options,
                                                last_chunk);
  *count = result.count;
  return result.error;
}

size_t bv8_base64_length_from_binary(uint64_t binary_length, uint64_t options) {
  return simdutf__base64_length_from_binary(binary_length, options);
}

size_t bv8_binary_to_base64(const uint8_t *input, size_t length, uint8_t *out, size_t capacity,
                            uint64_t options) {
  if (capacity < simdutf__base64_length_from_binary(length, options)) abort();
  return simdutf__binary_to_base64((const char *)input, length, (char *)out, options);
}

/* --- ICU ---------------------------------------------------------------------------------- */

size_t icu_get_default_locale(char *out, size_t length);
void icu_set_default_locale(const char *);
size_t icu_get_default_time_zone(char *out, size_t length);
bool icu_set_default_time_zone(const char *);
void udata_setCommonData_78(const void *, int *error);

/* ICU keeps the data, so this copies it once and never frees it. `malloc` aligns it to 16 bytes, which
 * is enough for ICU. Returns the error of ICU. */
int bv8_icu_set_common_data(const uint8_t *bytes, size_t length) {
  if (length < 32) return 3; /* U_INVALID_FORMAT_ERROR; ICU would read past the end. */
  void *copy = allocate(length);
  memcpy(copy, bytes, length);
  int error = 0;
  udata_setCommonData_78(copy, &error);
  if (error > 0) free(copy);
  return error > 0 ? error : 0;
}

static char *c_string(const char *text, size_t length) {
  if (memchr(text, 0, length)) return NULL;
  char *copy = allocate(length + 1);
  memcpy(copy, text, length);
  return copy;
}

size_t bv8_icu_get_default_locale(char *out, size_t capacity) {
  size_t length = icu_get_default_locale(out, capacity);
  return length < capacity ? length : capacity;
}

bool bv8_icu_set_default_locale(const char *locale, size_t length) {
  char *text = c_string(locale, length);
  bool ok = text;
  if (ok) icu_set_default_locale(text);
  free(text);
  return ok;
}

size_t bv8_icu_get_default_time_zone(char *out, size_t capacity) {
  size_t length = icu_get_default_time_zone(out, capacity);
  return length < capacity ? length : capacity;
}

bool bv8_icu_set_default_time_zone(const char *zone, size_t length) {
  char *text = c_string(zone, length);
  bool ok = text && icu_set_default_time_zone(text);
  free(text);
  return ok;
}
