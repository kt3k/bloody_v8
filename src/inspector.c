/* The V8 inspector, which speaks the Chrome DevTools Protocol.
 *
 * V8 keeps plain pointers from a session to its inspector and from both to the isolate. Here a session
 * holds a reference to its inspector, and both are closed when the isolate goes away, so that every
 * order of release is fine. Strings are UTF-8 on our side. */
#include <stdio.h>

#include "shim.h"

typedef struct V8Inspector V8Inspector;
typedef struct V8InspectorSession V8InspectorSession;
typedef struct V8StackTrace V8StackTrace;
typedef struct StringBuffer StringBuffer;
typedef struct RemoteObject RemoteObject;
typedef struct CppBytes CppBytes;
typedef struct HandleScope {
  uint64_t fields[3];
} HandleScope;

/* `v8_inspector::StringView`. */
typedef struct {
  bool is_8bit;
  size_t length;
  const void *characters;
} StringView;

/* `V8InspectorClient` and `V8Inspector::Channel` as C++ sees them. */
typedef struct {
  void *methods;
} Base;

typedef void (*GroupCallback)(uint64_t data, int context_group);
typedef void (*GuaranteedFinalizerCallback)(uint64_t data);
typedef int64_t (*UniqueIdCallback)(uint64_t data);
typedef void (*ConsoleCallback)(uint64_t data, int context_group, int level, const char *message,
                                size_t message_length, const char *url, size_t url_length,
                                uint32_t line, uint32_t column);
typedef Handle (*ValueTextCallback)(uint64_t data, Handle context, Handle value);
typedef Handle (*DefaultContextCallback)(uint64_t data, int context_group);
typedef Handle (*ResourceUrlCallback)(uint64_t data, const char *name, size_t length);
typedef void (*ResponseCallback)(uint64_t data, int call_id, const char *message, size_t length);
typedef void (*NotificationCallback)(uint64_t data, const char *message, size_t length);
typedef Handle (*InspectableCallback)(uint64_t data, Handle context);

void v8__HandleScope__CONSTRUCT(HandleScope *, Isolate *);
void v8__HandleScope__DESTRUCT(HandleScope *);
void v8__Isolate__Enter(Isolate *);
void v8__Isolate__Exit(Isolate *);
Isolate *v8__Isolate__GetCurrent(void);
Handle v8__Undefined(Isolate *);
int v8__String__Length(Handle);
void v8__String__Write_v2(Handle, Isolate *, uint32_t offset, uint32_t length, uint16_t *, int flags);

void v8_inspector__V8InspectorClient__BASE__CONSTRUCT(Base *);
void v8_inspector__V8Inspector__Channel__BASE__CONSTRUCT(Base *);
V8Inspector *v8_inspector__V8Inspector__create(Isolate *, Base *client);
void v8_inspector__V8Inspector__DELETE(V8Inspector *);
V8InspectorSession *v8_inspector__V8Inspector__connect(V8Inspector *, int group, Base *channel,
                                                       StringView state, int trust_level);
void v8_inspector__V8Inspector__contextCreated(V8Inspector *, Handle context, int group,
                                               StringView name, StringView aux_data);
void v8_inspector__V8Inspector__contextDestroyed(V8Inspector *, Handle context);
void v8_inspector__V8Inspector__idleStarted(V8Inspector *);
void v8_inspector__V8Inspector__idleFinished(V8Inspector *);
void v8_inspector__V8Inspector__asyncTaskScheduled(V8Inspector *, StringView name, void *task,
                                                   bool recurring);
void v8_inspector__V8Inspector__asyncTaskCanceled(V8Inspector *, void *task);
void v8_inspector__V8Inspector__asyncTaskStarted(V8Inspector *, void *task);
void v8_inspector__V8Inspector__asyncTaskFinished(V8Inspector *, void *task);
void v8_inspector__V8Inspector__allAsyncTasksCanceled(V8Inspector *);
unsigned v8_inspector__V8Inspector__exceptionThrown(V8Inspector *, Handle context,
                                                    StringView message, Handle exception,
                                                    StringView detailed, StringView url,
                                                    unsigned line, unsigned column, V8StackTrace *,
                                                    int script_id);
V8StackTrace *v8_inspector__V8Inspector__createStackTrace(V8Inspector *, Handle stack_trace);
void v8_inspector__V8InspectorSession__DELETE(V8InspectorSession *);
bool v8_inspector__V8InspectorSession__canDispatchMethod(StringView);
void v8_inspector__V8InspectorSession__dispatchProtocolMessage(V8InspectorSession *, StringView);
void v8_inspector__V8InspectorSession__releaseObjectGroup(V8InspectorSession *, StringView);
RemoteObject *v8_inspector__V8InspectorSession__wrapObject(V8InspectorSession *, Handle context,
                                                           Handle value, StringView group,
                                                           bool preview);
bool v8_inspector__V8InspectorSession__unwrapObject(V8InspectorSession *, StringBuffer **error,
                                                    StringView id, Handle *value, Handle *context,
                                                    StringBuffer **group);
void v8_inspector__V8InspectorSession__schedulePauseOnNextStatement(V8InspectorSession *,
                                                                    StringView reason,
                                                                    StringView details);
void v8_inspector__V8InspectorSession__cancelPauseOnNextStatement(V8InspectorSession *);
void *v8_inspector__V8InspectorSession__Inspectable__NEW(void *impl);
void v8_inspector__V8InspectorSession__addInspectedObject(V8InspectorSession *, void *inspectable);
StringView v8_inspector__StringBuffer__string(const StringBuffer *);
StringBuffer *v8_inspector__StringBuffer__create(StringView);
void v8_inspector__StringBuffer__DELETE(StringBuffer *);
CppBytes *v8_inspector__RemoteObject__toBytes(const RemoteObject *);
void v8_inspector__RemoteObject__DELETE(RemoteObject *);
CppBytes *crdtp__vec_u8__new(void);
void crdtp__vec_u8__DELETE(CppBytes *);
size_t crdtp__vec_u8__size(const CppBytes *);
void crdtp__vec_u8__copy(const CppBytes *, uint8_t *out);
bool crdtp__json__ConvertCBORToJSON(const uint8_t *, size_t, CppBytes *out);
bool crdtp__json__ConvertJSONToCBOR(const uint8_t *, size_t, CppBytes *out);

/* --- Strings ------------------------------------------------------------------------------ */

/* A `StringView` and the memory behind it. */
typedef struct {
  StringView view;
  uint16_t *units; /* NULL if the view borrows its characters. */
} Text;

/* V8 takes Latin-1 or UTF-16. ASCII is both UTF-8 and Latin-1. `data` must be valid UTF-8. */
static Text text_of(const char *data, size_t length) {
  const uint8_t *bytes = (const uint8_t *)data;
  size_t ascii = 0;
  while (ascii < length && bytes[ascii] < 0x80) ascii++;
  if (ascii == length) return (Text){{true, length, data}, NULL};
  uint16_t *units = allocate(length * sizeof(uint16_t));
  size_t count = 0;
  for (size_t i = 0; i < length;) {
    uint32_t code = bytes[i++];
    int more = code >= 0xf0 ? 3 : code >= 0xe0 ? 2 : code >= 0xc0 ? 1 : 0;
    if (more) code &= 0x3f >> more;
    for (; more && i < length; more--) code = code << 6 | (bytes[i++] & 0x3f);
    if (code >= 0x10000) {
      units[count++] = (uint16_t)(0xd7c0 + (code >> 10));
      units[count++] = (uint16_t)(0xdc00 | (code & 0x3ff));
    } else {
      units[count++] = (uint16_t)code;
    }
  }
  return (Text){{false, count, units}, units};
}

static void text_free(Text *text) { free(text->units); }

/* Returns UTF-8. A lone surrogate becomes U+FFFD. */
static Bytes *bytes_of_view(StringView view) {
  const uint8_t *narrow = view.characters;
  const uint16_t *wide = view.characters;
  Bytes *self = malloc(sizeof(Bytes) + 3 * view.length);
  if (!self) abort();
  uint8_t *out = self->data;
  for (size_t i = 0; i < view.length; i++) {
    uint32_t code = view.is_8bit ? narrow[i] : wide[i];
    if (code >= 0xd800 && code < 0xe000) {
      bool pair = code < 0xdc00 && i + 1 < view.length && (wide[i + 1] & 0xfc00) == 0xdc00;
      code = pair ? 0x10000 + ((code & 0x3ff) << 10 | (wide[++i] & 0x3ff)) : 0xfffd;
    }
    if (code < 0x80) {
      *out++ = (uint8_t)code;
      continue;
    }
    int more = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
    *out++ = (uint8_t)((0xff00 >> (more + 1) & 0xff) | code >> 6 * more);
    while (more--) *out++ = (uint8_t)(0x80 | (code >> 6 * more & 0x3f));
  }
  self->length = (size_t)(out - self->data);
  return self;
}

static Bytes *bytes_of_buffer(StringBuffer *buffer) {
  Bytes *bytes = bytes_of_view(v8_inspector__StringBuffer__string(buffer));
  v8_inspector__StringBuffer__DELETE(buffer);
  return bytes;
}

static Bytes *bytes_of_cpp(CppBytes *cpp) {
  Bytes *bytes = malloc(sizeof(Bytes) + crdtp__vec_u8__size(cpp));
  if (!bytes) abort();
  bytes->length = crdtp__vec_u8__size(cpp);
  if (bytes->length) crdtp__vec_u8__copy(cpp, bytes->data);
  crdtp__vec_u8__DELETE(cpp);
  return bytes;
}

/* Returns NULL if `string_or_null` is. */
static StringBuffer *buffer_of_string(Isolate *isolate, Handle string_or_null) {
  if (!string_or_null) return NULL;
  size_t length = (size_t)v8__String__Length(string_or_null);
  uint16_t *units = allocate((length + 1) * sizeof(uint16_t));
  v8__String__Write_v2(string_or_null, isolate, 0, (uint32_t)length, units, 0);
  StringBuffer *buffer = v8_inspector__StringBuffer__create((StringView){false, length, units});
  free(units);
  return buffer;
}

/* --- Inspectors and sessions -------------------------------------------------------------- */

typedef struct {
  GroupCallback run_message_loop_on_pause, run_if_waiting_for_debugger;
  GuaranteedFinalizerCallback quit_message_loop_on_pause;
  UniqueIdCallback generate_unique_id;
  ConsoleCallback console_api_message;
  ValueTextCallback value_subtype, description_for_value_subtype;
  DefaultContextCallback ensure_default_context_in_group;
  ResourceUrlCallback resource_name_to_url;
  uint64_t data;
} Client;

typedef struct Inspector {
  Node node; /* First, so that a `Node *` in `Annex.inspectors` is an `Inspector *`. */
  Base base;
  Annex *annex;
  V8Inspector *inner; /* NULL once the isolate is gone. */
  size_t references;
  size_t active; /* How many of our callbacks are running. */
  Node sessions;
  Client client;
} Inspector;

typedef struct Session {
  Node node; /* First, as above. */
  Base base;
  Inspector *inspector;
  V8InspectorSession *inner; /* NULL once the isolate is gone. */
  size_t references;
  size_t active;
  ResponseCallback send_response;
  NotificationCallback send_notification;
  GuaranteedFinalizerCallback flush_protocol_notifications;
  uint64_t data;
} Session;

#define CONTAINER(type, base_pointer) \
  ((type *)((char *)(base_pointer) - offsetof(type, base)))

static void check_idle(size_t active) {
  if (!active) return;
  fprintf(stderr, "bloody_v8: an inspector or session was released from its own callback\n");
  abort();
}

static void session_close(Session *self) {
  if (!self->inner) return;
  check_idle(self->active);
  node_unlink(&self->node);
  V8InspectorSession *inner = self->inner;
  self->inner = NULL;
  v8_inspector__V8InspectorSession__DELETE(inner);
}

static void inspector_close(Inspector *self) {
  if (!self->inner) return;
  check_idle(self->active);
  while (self->sessions.next != &self->sessions) session_close((Session *)self->sessions.next);
  node_unlink(&self->node);
  v8_inspector__V8Inspector__DELETE(self->inner);
  self->inner = NULL;
}

/* V8 expects that the isolate is entered and has a handle scope. */
static void enter(Isolate *isolate, HandleScope *scope) {
  v8__Isolate__Enter(isolate);
  v8__HandleScope__CONSTRUCT(scope, isolate);
}

static void leave(Isolate *isolate, HandleScope *scope) {
  v8__HandleScope__DESTRUCT(scope);
  v8__Isolate__Exit(isolate);
}

void inspectors_close(Annex *annex) {
  if (annex->inspectors.next == &annex->inspectors) return;
  HandleScope scope;
  enter(annex->isolate, &scope);
  while (annex->inspectors.next != &annex->inspectors) {
    inspector_close((Inspector *)annex->inspectors.next);
  }
  leave(annex->isolate, &scope);
}

static void inspector_release(Inspector *self) {
  if (--self->references) return;
  if (self->inner) {
    Isolate *isolate = self->annex->isolate;
    HandleScope scope;
    enter(isolate, &scope);
    inspector_close(self);
    leave(isolate, &scope);
  }
  annex_release(self->annex);
  free(self);
}

Inspector *bv8_inspector_new(Isolate *isolate, GroupCallback run_message_loop_or_null,
                             GuaranteedFinalizerCallback quit_message_loop_or_null,
                             GroupCallback run_if_waiting_or_null,
                             UniqueIdCallback unique_id_or_null, ConsoleCallback console_or_null,
                             ValueTextCallback value_subtype_or_null,
                             ValueTextCallback description_or_null,
                             DefaultContextCallback default_context_or_null,
                             ResourceUrlCallback resource_url_or_null, uint64_t user_data) {
  Inspector *self = allocate(sizeof(Inspector));
  self->client = (Client){
      .run_message_loop_on_pause = run_message_loop_or_null,
      .quit_message_loop_on_pause = quit_message_loop_or_null,
      .run_if_waiting_for_debugger = run_if_waiting_or_null,
      .generate_unique_id = unique_id_or_null,
      .console_api_message = console_or_null,
      .value_subtype = value_subtype_or_null,
      .description_for_value_subtype = description_or_null,
      .ensure_default_context_in_group = default_context_or_null,
      .resource_name_to_url = resource_url_or_null,
      .data = user_data,
  };
  self->annex = annex_of(isolate);
  self->annex->handles++;
  self->references = 1;
  node_init(&self->sessions);
  node_link(&self->annex->inspectors, &self->node);
  v8_inspector__V8InspectorClient__BASE__CONSTRUCT(&self->base);
  self->inner = v8_inspector__V8Inspector__create(isolate, &self->base);
  return self;
}

Inspector *bv8_inspector_share(Inspector *self) {
  self->references++;
  return self;
}

void bv8_inspector_release(Inspector *self) { inspector_release(self); }

bool bv8_inspector_belongs_to(Inspector *self, Isolate *isolate) {
  return self->inner && self->annex->isolate == isolate;
}

void bv8_inspector_context_created(Inspector *self, Handle context, int context_group,
                                   const char *human_name, size_t length, const char *aux_data,
                                   size_t aux_length) {
  Text name = text_of(human_name, length), aux = text_of(aux_data, aux_length);
  v8_inspector__V8Inspector__contextCreated(self->inner, context, context_group, name.view, aux.view);
  text_free(&name);
  text_free(&aux);
}

void bv8_inspector_context_destroyed(Inspector *self, Handle context) {
  v8_inspector__V8Inspector__contextDestroyed(self->inner, context);
}

void bv8_inspector_idle(Inspector *self, bool idle) {
  (idle ? v8_inspector__V8Inspector__idleStarted : v8_inspector__V8Inspector__idleFinished)(
      self->inner);
}

void bv8_inspector_async_task_scheduled(Inspector *self, const char *task_name, size_t length,
                                        uint64_t task, bool recurring) {
  Text name = text_of(task_name, length);
  v8_inspector__V8Inspector__asyncTaskScheduled(self->inner, name.view, (void *)(uintptr_t)task,
                                                recurring);
  text_free(&name);
}

void bv8_inspector_async_task_canceled(Inspector *self, uint64_t task) {
  v8_inspector__V8Inspector__asyncTaskCanceled(self->inner, (void *)(uintptr_t)task);
}

void bv8_inspector_async_task_started(Inspector *self, uint64_t task) {
  v8_inspector__V8Inspector__asyncTaskStarted(self->inner, (void *)(uintptr_t)task);
}

void bv8_inspector_async_task_finished(Inspector *self, uint64_t task) {
  v8_inspector__V8Inspector__asyncTaskFinished(self->inner, (void *)(uintptr_t)task);
}

void bv8_inspector_all_async_tasks_canceled(Inspector *self) {
  v8_inspector__V8Inspector__allAsyncTasksCanceled(self->inner);
}

uint32_t bv8_inspector_exception_thrown(Inspector *self, Handle context, const char *message,
                                        size_t length, Handle exception, const char *detailed,
                                        size_t detailed_length, const char *url, size_t url_length,
                                        uint32_t line, uint32_t column, Handle stack_or_null,
                                        int script_id) {
  Text texts[] = {text_of(message, length), text_of(detailed, detailed_length),
                  text_of(url, url_length)};
  V8StackTrace *stack =
      stack_or_null ? v8_inspector__V8Inspector__createStackTrace(self->inner, stack_or_null) : NULL;
  uint32_t id = v8_inspector__V8Inspector__exceptionThrown(
      self->inner, context, texts[0].view, exception, texts[1].view, texts[2].view, line, column,
      stack, script_id);
  for (int i = 0; i < 3; i++) text_free(&texts[i]);
  return id;
}

Session *bv8_inspector_connect(Inspector *inspector, int context_group, const char *state,
                               size_t length, bool fully_trusted, ResponseCallback send_response,
                               NotificationCallback send_notification,
                               GuaranteedFinalizerCallback flush_or_null, uint64_t user_data) {
  Session *self = allocate(sizeof(Session));
  self->inspector = inspector;
  inspector->references++;
  self->references = 1;
  self->send_response = send_response;
  self->send_notification = send_notification;
  self->flush_protocol_notifications = flush_or_null;
  self->data = user_data;
  node_link(&inspector->sessions, &self->node);
  v8_inspector__V8Inspector__Channel__BASE__CONSTRUCT(&self->base);
  Text text = text_of(state, length);
  self->inner = v8_inspector__V8Inspector__connect(inspector->inner, context_group, &self->base,
                                                   text.view, fully_trusted);
  text_free(&text);
  return self;
}

Session *bv8_session_share(Session *self) {
  self->references++;
  return self;
}

void bv8_session_release(Session *self) {
  if (--self->references) return;
  if (self->inner) {
    Isolate *isolate = self->inspector->annex->isolate;
    HandleScope scope;
    enter(isolate, &scope);
    session_close(self);
    leave(isolate, &scope);
  }
  inspector_release(self->inspector);
  free(self);
}

bool bv8_session_belongs_to(Session *self, Isolate *isolate) {
  return self->inner && self->inspector->annex->isolate == isolate;
}

bool bv8_session_can_dispatch_method(const char *method, size_t length) {
  Text text = text_of(method, length);
  bool can = v8_inspector__V8InspectorSession__canDispatchMethod(text.view);
  text_free(&text);
  return can;
}

void bv8_session_dispatch(Session *self, const char *message, size_t length) {
  Text text = text_of(message, length);
  v8_inspector__V8InspectorSession__dispatchProtocolMessage(self->inner, text.view);
  text_free(&text);
}

void bv8_session_release_object_group(Session *self, const char *group, size_t length) {
  Text text = text_of(group, length);
  v8_inspector__V8InspectorSession__releaseObjectGroup(self->inner, text.view);
  text_free(&text);
}

/* Returns CBOR, or NULL if the inspector does not know the context. */
Bytes *bv8_session_wrap_object(Session *self, Handle context, Handle value, const char *group,
                               size_t length, bool generate_preview) {
  Text text = text_of(group, length);
  RemoteObject *object = v8_inspector__V8InspectorSession__wrapObject(self->inner, context, value,
                                                                      text.view, generate_preview);
  text_free(&text);
  if (!object) return NULL;
  Bytes *bytes = bytes_of_cpp(v8_inspector__RemoteObject__toBytes(object));
  v8_inspector__RemoteObject__DELETE(object);
  return bytes;
}

/* On success, this returns the object group and fills the handles in `out`, a value and a context.
 * Otherwise it returns the error and leaves them zero. */
Bytes *bv8_session_unwrap_object(Session *self, const char *object_id, size_t length,
                                 uint64_t *out) {
  Text text = text_of(object_id, length);
  StringBuffer *error = NULL, *group = NULL;
  Handle value = NULL, context = NULL;
  bool ok = v8_inspector__V8InspectorSession__unwrapObject(self->inner, &error, text.view, &value,
                                                           &context, &group);
  text_free(&text);
  out[0] = ok ? (uintptr_t)value : 0;
  out[1] = ok ? (uintptr_t)context : 0;
  StringBuffer *result = ok ? group : error;
  return result ? bytes_of_buffer(result) : bytes_new(NULL, 0);
}

void bv8_session_schedule_pause(Session *self, const char *reason, size_t length,
                                const char *details, size_t details_length) {
  Text why = text_of(reason, length), more = text_of(details, details_length);
  v8_inspector__V8InspectorSession__schedulePauseOnNextStatement(self->inner, why.view, more.view);
  text_free(&why);
  text_free(&more);
}

void bv8_session_cancel_pause(Session *self) {
  v8_inspector__V8InspectorSession__cancelPauseOnNextStatement(self->inner);
}

typedef struct {
  InspectableCallback get;
  GuaranteedFinalizerCallback drop;
  uint64_t data;
} Inspectable;

void bv8_session_add_inspected_object(Session *self, InspectableCallback get,
                                      GuaranteedFinalizerCallback drop_or_null,
                                      uint64_t user_data) {
  Inspectable *impl = allocate(sizeof(Inspectable));
  *impl = (Inspectable){get, drop_or_null, user_data};
  v8_inspector__V8InspectorSession__addInspectedObject(
      self->inner, v8_inspector__V8InspectorSession__Inspectable__NEW(impl));
}

/* Returns NULL if the input is not valid. */
Bytes *bv8_convert_protocol_message(const uint8_t *message, size_t length, bool to_json) {
  CppBytes *out = crdtp__vec_u8__new();
  bool ok = (to_json ? crdtp__json__ConvertCBORToJSON : crdtp__json__ConvertJSONToCBOR)(
      message, length, out);
  if (ok) return bytes_of_cpp(out);
  crdtp__vec_u8__DELETE(out);
  return NULL;
}

/* --- The methods of the C++ classes ------------------------------------------------------- */

int64_t v8_inspector__V8InspectorClient__BASE__generateUniqueId(Base *base) {
  Inspector *self = CONTAINER(Inspector, base);
  if (!self->client.generate_unique_id) return 0; /* V8 makes one itself. */
  self->active++;
  int64_t id = self->client.generate_unique_id(self->client.data);
  self->active--;
  return id;
}

void v8_inspector__V8InspectorClient__BASE__runMessageLoopOnPause(Base *base, int group) {
  Inspector *self = CONTAINER(Inspector, base);
  if (!self->client.run_message_loop_on_pause) return;
  self->active++;
  self->client.run_message_loop_on_pause(self->client.data, group);
  self->active--;
}

void v8_inspector__V8InspectorClient__BASE__quitMessageLoopOnPause(Base *base) {
  Inspector *self = CONTAINER(Inspector, base);
  if (!self->client.quit_message_loop_on_pause) return;
  self->active++;
  self->client.quit_message_loop_on_pause(self->client.data);
  self->active--;
}

void v8_inspector__V8InspectorClient__BASE__runIfWaitingForDebugger(Base *base, int group) {
  Inspector *self = CONTAINER(Inspector, base);
  if (!self->client.run_if_waiting_for_debugger) return;
  self->active++;
  self->client.run_if_waiting_for_debugger(self->client.data, group);
  self->active--;
}

void v8_inspector__V8InspectorClient__BASE__consoleAPIMessage(Base *base, int group, int level,
                                                              const StringView *message,
                                                              const StringView *url, unsigned line,
                                                              unsigned column, V8StackTrace *stack) {
  (void)stack; /* V8 owns it. */
  Inspector *self = CONTAINER(Inspector, base);
  if (!self->client.console_api_message) return;
  Bytes *text = bytes_of_view(*message), *source = bytes_of_view(*url);
  self->active++;
  self->client.console_api_message(self->client.data, group, level, (const char *)text->data,
                                   text->length, (const char *)source->data, source->length, line,
                                   column);
  self->active--;
  free(text);
  free(source);
}

static StringBuffer *value_text(Inspector *self, ValueTextCallback callback, Handle context,
                                Handle value) {
  if (!callback) return NULL;
  Isolate *isolate = self->annex->isolate;
  HandleScope scope;
  v8__HandleScope__CONSTRUCT(&scope, isolate);
  self->active++;
  StringBuffer *buffer = buffer_of_string(isolate, callback(self->client.data, context, value));
  self->active--;
  v8__HandleScope__DESTRUCT(&scope);
  return buffer;
}

StringBuffer *v8_inspector__V8InspectorClient__BASE__valueSubtype(Base *base, Handle context,
                                                                  Handle value) {
  Inspector *self = CONTAINER(Inspector, base);
  return value_text(self, self->client.value_subtype, context, value);
}

StringBuffer *v8_inspector__V8InspectorClient__BASE__descriptionForValueSubtype(Base *base,
                                                                                Handle context,
                                                                                Handle value) {
  Inspector *self = CONTAINER(Inspector, base);
  return value_text(self, self->client.description_for_value_subtype, context, value);
}

Handle v8_inspector__V8InspectorClient__BASE__ensureDefaultContextInGroup(Base *base, int group) {
  Inspector *self = CONTAINER(Inspector, base);
  if (!self->client.ensure_default_context_in_group) return NULL;
  self->active++;
  Handle context = self->client.ensure_default_context_in_group(self->client.data, group);
  self->active--;
  return context;
}

StringBuffer *v8_inspector__V8InspectorClient__BASE__resourceNameToUrl(Base *base,
                                                                       const StringView *view) {
  Inspector *self = CONTAINER(Inspector, base);
  if (!self->client.resource_name_to_url) return NULL;
  Isolate *isolate = self->annex->isolate;
  Bytes *name = bytes_of_view(*view);
  HandleScope scope;
  v8__HandleScope__CONSTRUCT(&scope, isolate);
  self->active++;
  StringBuffer *buffer = buffer_of_string(
      isolate, self->client.resource_name_to_url(self->client.data, (const char *)name->data,
                                                 name->length));
  self->active--;
  v8__HandleScope__DESTRUCT(&scope);
  free(name);
  return buffer;
}

/* These two own `message`. */

void v8_inspector__V8Inspector__Channel__BASE__sendResponse(Base *base, int call_id,
                                                            StringBuffer *message) {
  Session *self = CONTAINER(Session, base);
  Bytes *text = bytes_of_buffer(message);
  self->active++;
  self->send_response(self->data, call_id, (const char *)text->data, text->length);
  self->active--;
  free(text);
}

void v8_inspector__V8Inspector__Channel__BASE__sendNotification(Base *base, StringBuffer *message) {
  Session *self = CONTAINER(Session, base);
  Bytes *text = bytes_of_buffer(message);
  self->active++;
  self->send_notification(self->data, (const char *)text->data, text->length);
  self->active--;
  free(text);
}

void v8_inspector__V8Inspector__Channel__BASE__flushProtocolNotifications(Base *base) {
  Session *self = CONTAINER(Session, base);
  if (!self->flush_protocol_notifications) return;
  self->active++;
  self->flush_protocol_notifications(self->data);
  self->active--;
}

/* rusty_v8 has opened a handle scope, from which the result escapes. */
Handle v8_inspector__V8InspectorSession__Inspectable__BASE__get(void *raw, Handle context) {
  Inspectable *impl = raw;
  Handle value = impl->get(impl->data, context);
  return value ? value : v8__Undefined(v8__Isolate__GetCurrent());
}

void v8_inspector__V8InspectorSession__Inspectable__BASE__DROP(void *raw) {
  Inspectable *impl = raw;
  if (impl->drop) impl->drop(impl->data);
  free(impl);
}
