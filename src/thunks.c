/* Callbacks that return a handle to V8.
 *
 * In C++ they return a `v8::MaybeLocal`. Elsewhere a compiler returns that like a pointer, but for
 * MSVC the class has constructors, so the caller passes the address of the result as a hidden first
 * argument, and the callback returns this address. The program's callbacks return a plain handle on
 * every system. So on Windows, V8 gets a thunk.
 *
 * V8 passes no data to these callbacks, so each thunk serves one callback. They are functions of the
 * program, so there are few, and a thunk is never freed. */
#include "shim.h"

typedef Handle (*SyntheticModuleEvaluationSteps)(Handle context, Handle module);
typedef Handle (*PrepareStackTraceCallback)(Handle context, Handle error, Handle sites);
typedef Handle (*ResolveModuleCallback)(Handle context, Handle specifier, Handle attributes,
                                        Handle referrer);
typedef Handle (*HostImportModuleDynamicallyCallback)(Handle context, Handle options, Handle name,
                                                      Handle specifier, Handle attributes);
typedef Handle (*HostImportModuleWithPhaseDynamicallyCallback)(Handle context, Handle options,
                                                               Handle name, Handle specifier,
                                                               int phase, Handle attributes);

Handle v8__Module__CreateSyntheticModule(Isolate *, Handle name, size_t length,
                                         const Handle *export_names,
                                         SyntheticModuleEvaluationSteps);
int v8__Module__InstantiateModule(Handle, Handle context, ResolveModuleCallback,
                                  ResolveModuleCallback source);
void v8__Isolate__SetPrepareStackTraceCallback(Isolate *, PrepareStackTraceCallback);
void v8__Isolate__SetHostImportModuleDynamicallyCallback(Isolate *,
                                                         HostImportModuleDynamicallyCallback);
void v8__Isolate__SetHostImportModuleWithPhaseDynamicallyCallback(
    Isolate *, HostImportModuleWithPhaseDynamicallyCallback);

#ifdef _WIN32

#include <stdio.h>

enum { THUNKS = 64 };
typedef void (*AnyFunction)(void);

/* Returns the index of `callback` in `slots`, after adding it if it is new. */
static int thunk_index(AnyFunction *slots, AnyFunction callback) {
  static Lock lock = LOCK_INITIALIZER;
  lock_acquire(&lock);
  int i = 0;
  while (i < THUNKS && slots[i] && slots[i] != callback) i++;
  if (i == THUNKS) {
    fprintf(stderr, "bloody_v8: more than %d different callbacks of one kind\n", THUNKS);
    abort();
  }
  slots[i] = callback;
  lock_release(&lock);
  return i;
}

#define EIGHT(X, kind, n) \
  X(kind, n##0) X(kind, n##1) X(kind, n##2) X(kind, n##3) \
  X(kind, n##4) X(kind, n##5) X(kind, n##6) X(kind, n##7)
/* The numbers are octal. */
#define ALL(X, kind) \
  EIGHT(X, kind, 00) EIGHT(X, kind, 01) EIGHT(X, kind, 02) EIGHT(X, kind, 03) \
  EIGHT(X, kind, 04) EIGHT(X, kind, 05) EIGHT(X, kind, 06) EIGHT(X, kind, 07)

#define DEFINE(kind, n)                                          \
  static Handle *kind##_##n(Handle *result kind##_PARAMETERS) {  \
    *result = ((kind)kind##_slots[n])(kind##_ARGUMENTS);         \
    return result;                                               \
  }
#define NAME(kind, n) (AnyFunction)kind##_##n,
#define THUNKS_FOR(kind)                                         \
  static AnyFunction kind##_slots[THUNKS];                       \
  ALL(DEFINE, kind)                                              \
  static const AnyFunction kind##_thunks[THUNKS] = {ALL(NAME, kind)}; \
  static kind thunk_##kind(kind callback) {                      \
    return (kind)kind##_thunks[thunk_index(kind##_slots, (AnyFunction)callback)]; \
  }

#define SyntheticModuleEvaluationSteps_PARAMETERS , Handle a, Handle b
#define SyntheticModuleEvaluationSteps_ARGUMENTS a, b
#define PrepareStackTraceCallback_PARAMETERS , Handle a, Handle b, Handle c
#define PrepareStackTraceCallback_ARGUMENTS a, b, c
#define ResolveModuleCallback_PARAMETERS , Handle a, Handle b, Handle c, Handle d
#define ResolveModuleCallback_ARGUMENTS a, b, c, d
#define HostImportModuleDynamicallyCallback_PARAMETERS , Handle a, Handle b, Handle c, Handle d, Handle e
#define HostImportModuleDynamicallyCallback_ARGUMENTS a, b, c, d, e
#define HostImportModuleWithPhaseDynamicallyCallback_PARAMETERS \
  , Handle a, Handle b, Handle c, Handle d, int phase, Handle e
#define HostImportModuleWithPhaseDynamicallyCallback_ARGUMENTS a, b, c, d, phase, e

THUNKS_FOR(SyntheticModuleEvaluationSteps)
THUNKS_FOR(PrepareStackTraceCallback)
THUNKS_FOR(ResolveModuleCallback)
THUNKS_FOR(HostImportModuleDynamicallyCallback)
THUNKS_FOR(HostImportModuleWithPhaseDynamicallyCallback)

#define THUNK(kind, callback) thunk_##kind(callback)

#else

#define THUNK(kind, callback) (callback)

#endif

Handle bv8_module_create_synthetic(Isolate *isolate, Handle name, size_t length,
                                   const Handle export_names[],
                                   SyntheticModuleEvaluationSteps steps) {
  return v8__Module__CreateSyntheticModule(isolate, name, length, export_names,
                                           THUNK(SyntheticModuleEvaluationSteps, steps));
}

int module_instantiate(Handle module, Handle context, ResolveModuleCallback resolve,
                       ResolveModuleCallback resolve_source) {
  return v8__Module__InstantiateModule(module, context, THUNK(ResolveModuleCallback, resolve),
                                       THUNK(ResolveModuleCallback, resolve_source));
}

void bv8_isolate_set_prepare_stack_trace_callback(Isolate *isolate,
                                                  PrepareStackTraceCallback callback) {
  v8__Isolate__SetPrepareStackTraceCallback(isolate, THUNK(PrepareStackTraceCallback, callback));
}

void bv8_isolate_set_host_import_module_dynamically_callback(
    Isolate *isolate, HostImportModuleDynamicallyCallback callback) {
  v8__Isolate__SetHostImportModuleDynamicallyCallback(
      isolate, THUNK(HostImportModuleDynamicallyCallback, callback));
}

void bv8_isolate_set_host_import_module_with_phase_dynamically_callback(
    Isolate *isolate, HostImportModuleWithPhaseDynamicallyCallback callback) {
  v8__Isolate__SetHostImportModuleWithPhaseDynamicallyCallback(
      isolate, THUNK(HostImportModuleWithPhaseDynamicallyCallback, callback));
}
