#include "http.h"
#include "system/platform.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

/* Legacy Mini Postman transport, retained for already installed packages. */
static atomic_int http_state;
static char       http_output[4097];
static size_t     http_length;
static int        http_truncated, http_code;

#define FETCH_LIMIT (1024 * 1024)
#define FETCH_METADATA_LIMIT (128 * 1024)

/* Only the UI thread owns the slots. The worker publishes its result via done. */
struct fetch_result {
  JSContext *owner;
  JSValue resolve, reject;
  atomic_int done;
  int        busy, code, too_large;
  size_t     length;
  char      *body, *metadata;
};
static struct fetch_result fetch_slots[4];

struct http_request {
  char                *url, *method, *headers, *body;
  struct fetch_result *fetch;
  int                  follow;
};

static void *http_worker(void *argument) {
  struct http_request *request = argument;
  int                  descriptors[2], code = -1;
  size_t               length    = 0;
  int                  truncated = 0;
  struct fetch_result *fetch     = request->fetch;
  FILE                *metadata  = fetch ? tmpfile() : NULL;
  size_t               capacity  = fetch ? FETCH_LIMIT + 1 : sizeof(http_output);
  char                *output    = fetch ? malloc(capacity) : http_output;
  if (output && (!fetch || metadata) && pipe2(descriptors, O_CLOEXEC) == 0) {
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions) == 0) {
      char  *args[80] = {"/bin/curl", "--disable", "--silent", "--globoff", "--proto", "=http,https", "--cacert", "/etc/curl-ca.pem", "--max-time", "15", "--url", request->url};
      size_t next     = 12;
      if (fetch) {
        args[next++] = "--compressed";
        args[next++] = "--write-out";
        args[next++] = "%{stderr}%{response_code}\n%{num_redirects}\n%{url_effective}\n%{header_json}";
        if (request->follow) {
          args[next++] = "--follow";
          args[next++] = "--max-redirs";
          args[next++] = "20";
        }
      } else {
        args[next++] = "--show-error";
        args[next++] = "--include";
      }
      if (request->method) {
        if (!strcmp(request->method, "HEAD")) {
          args[next++] = "--head";
          if (fetch) {
            args[next++] = "--output";
            args[next++] = "/dev/null";
          }
        } else if (!fetch || (strcmp(request->method, "GET") && (strcmp(request->method, "POST") || !*request->body))) {
          args[next++] = "--request";
          args[next++] = request->method;
        }
        if (*request->body) {
          args[next++] = "--data-raw";
          args[next++] = request->body;
        }
        char *rest = request->headers;
        while (*rest) {
          char *line = strsep(&rest, "\n");
          if (fetch && line[strlen(line) - 1] == ':') line[strlen(line) - 1] = ';';
          args[next++] = "--header";
          args[next++] = line;
          if (!rest) break;
        }
      }
      char *env[] = {"PATH=/bin", NULL};
      pid_t child;
      if (posix_spawn_file_actions_adddup2(&actions, descriptors[1], STDOUT_FILENO) == 0 && posix_spawn_file_actions_adddup2(&actions, fetch ? fileno(metadata) : descriptors[1], STDERR_FILENO) == 0 &&
          posix_spawn(&child, args[0], &actions, NULL, args, env) == 0) {
        close(descriptors[1]);
        descriptors[1] = -1;
        while (length < capacity) {
          ssize_t count = read(descriptors[0], output + length, capacity - length);
          if (count < 0 && errno == EINTR) continue;
          if (count <= 0) break;
          length += count;
        }
        truncated = length == capacity;
        if (truncated && !fetch) {
          char    discard[4096];
          ssize_t count;
          do {
            count = read(descriptors[0], discard, sizeof(discard));
          } while (count > 0 || (count < 0 && errno == EINTR));
        }
        close(descriptors[0]);
        descriptors[0] = -1;
        int   status;
        pid_t result;
        do {
          result = waitpid(child, &status, 0);
        } while (result < 0 && errno == EINTR);
        if (result == child && WIFEXITED(status)) code = WEXITSTATUS(status);
      }
      posix_spawn_file_actions_destroy(&actions);
    }
    if (descriptors[0] >= 0) close(descriptors[0]);
    if (descriptors[1] >= 0) close(descriptors[1]);
  }
  free(request);
  if (fetch) {
    fetch->code      = code;
    fetch->too_large = truncated;
    if (!code && !truncated) {
      char *details = malloc(FETCH_METADATA_LIMIT + 1);
      if (details) {
        rewind(metadata);
        size_t count = fread(details, 1, FETCH_METADATA_LIMIT, metadata);
        if (count && feof(metadata) && !ferror(metadata)) {
          details[count]  = 0;
          fetch->metadata = details;
          fetch->body     = output;
          fetch->length   = length;
          output          = NULL;
        } else
          free(details);
      }
    }
    if (metadata) fclose(metadata);
    free(output);
    atomic_store(&fetch->done, 1);
    return NULL;
  }
  http_length    = truncated ? sizeof(http_output) - 1 : length;
  http_truncated = truncated;
  http_code      = code;
  atomic_store(&http_state, 2);
  return NULL;
}

static int http_headers_valid(const char *headers) {
  for (int count = 0; *headers; count++) {
    size_t length = strcspn(headers, "\n");
    size_t name   = strspn(headers, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!#$%&'*+-.^_`|~");
    if (count == 20 || !name || name >= length || headers[name] != ':') return 0;
    for (size_t i = name + 1; i < length; i++)
      if ((unsigned char)headers[i] < 32 && headers[i] != '\t') return 0;
    headers += length;
    if (*headers) headers++;
  }
  return 1;
}

static JSValue start_http(JSContext *ctx, int argc, JSValueConst *argv, struct fetch_result *fetch, int follow) {
  if (argc != 4 || (!fetch && atomic_load(&http_state) == 1)) return JS_FALSE;
  const size_t limits[]  = {1024, 32, 4096, 8192};
  const char  *fields[4] = {0};
  size_t       sizes[4], total = 0;
  JSValue      result = JS_FALSE;
  for (int i = 0; i < argc; i++) {
    fields[i] = JS_ToCStringLen(ctx, &sizes[i], argv[i]);
    if (!fields[i]) {
      result = JS_EXCEPTION;
      goto done;
    }
    if (sizes[i] > limits[i] || strlen(fields[i]) != sizes[i]) goto done;
    total += sizes[i] + 1;
  }
  if (strncmp(fields[0], "https://", 8) && strncmp(fields[0], "http://", 7)) goto done;
  {
    const char *methods[] = {"GET", "HEAD", "POST", "PUT", "PATCH", "DELETE", "OPTIONS"};
    int         valid     = 0;
    for (size_t i = 0; i < sizeof(methods) / sizeof(*methods); i++) valid |= !strcmp(fields[1], methods[i]);
    if (fetch) valid = sizes[1] && strspn(fields[1], "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!#$%&'*+-.^_`|~") == sizes[1];
    if (!valid || !http_headers_valid(fields[2]) || ((!strcmp(fields[1], "HEAD") || (fetch && !strcmp(fields[1], "GET"))) && *fields[3])) goto done;
  }
  struct http_request *request = calloc(1, sizeof(*request) + total);
  if (!request) goto done;
  request->fetch        = fetch;
  request->follow       = follow;
  char **destinations[] = {&request->url, &request->method, &request->headers, &request->body};
  char  *buffer         = (char *)(request + 1);
  for (int i = 0; i < argc; i++) {
    *destinations[i] = buffer;
    memcpy(buffer, fields[i], sizes[i] + 1);
    buffer += sizes[i] + 1;
  }
  pthread_t worker;
  int       previous = atomic_load(&http_state);
  if (!fetch) atomic_store(&http_state, 1);
  if (pthread_create(&worker, NULL, http_worker, request) != 0) {
    if (!fetch) atomic_store(&http_state, previous);
    free(request);
  } else {
    pthread_detach(worker);
    result = JS_TRUE;
  }
done:
  for (int i = 0; i < argc; i++)
    if (fields[i]) JS_FreeCString(ctx, fields[i]);
  return result;
}

JSValue js_http_request(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  return start_http(ctx, argc, argv, NULL, 0);
}

JSValue js_http_result(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  int state = atomic_load(&http_state);
  if (state == 0 || state == 1) return JS_NewInt32(ctx, state);
  JSValue result = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, result, "output", JS_NewStringLen(ctx, http_output, http_length));
  JS_SetPropertyStr(ctx, result, "code", JS_NewInt32(ctx, http_code));
  JS_SetPropertyStr(ctx, result, "truncated", JS_NewBool(ctx, http_truncated));
  return result;
}

static void fetch_clear(struct fetch_result *slot) {
  free(slot->body);
  free(slot->metadata);
  slot->owner = NULL;
  slot->busy  = 0;
  slot->body = slot->metadata = NULL;
  atomic_store(&slot->done, 0);
}

void fetch_abandon(JSContext *ctx) {
  for (size_t i = 0; i < sizeof(fetch_slots) / sizeof(*fetch_slots); i++) {
    struct fetch_result *slot = &fetch_slots[i];
    if (ctx && slot->owner == ctx) {
      JS_FreeValue(ctx, slot->resolve);
      JS_FreeValue(ctx, slot->reject);
      slot->owner = NULL;
    }
    if (!slot->owner && atomic_load(&slot->done)) fetch_clear(slot);
  }
}

JSValue js_fetch_start(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (argc != 5) return JS_ThrowTypeError(ctx, "Invalid HTTP request");
  fetch_abandon(NULL);
  for (size_t i = 0; i < sizeof(fetch_slots) / sizeof(*fetch_slots); i++) {
    struct fetch_result *slot = &fetch_slots[i];
    if (slot->busy) continue;
    JSValue callbacks[2];
    JSValue promise = JS_NewPromiseCapability(ctx, callbacks);
    if (JS_IsException(promise)) return promise;
    slot->owner     = ctx;
    slot->busy      = 1;
    slot->resolve   = callbacks[0];
    slot->reject    = callbacks[1];
    JSValue started = start_http(ctx, 4, argv, slot, JS_ToBool(ctx, argv[4]));
    if (JS_IsException(started) || !JS_ToBool(ctx, started)) {
      JS_FreeValue(ctx, promise);
      JS_FreeValue(ctx, slot->resolve);
      JS_FreeValue(ctx, slot->reject);
      fetch_clear(slot);
      return JS_IsException(started) ? started : JS_ThrowTypeError(ctx, "Invalid HTTP request or could not start curl");
    }
    return promise;
  }
  return JS_ThrowTypeError(ctx, "Too many active HTTP requests");
}

static JSValue fetch_response(JSContext *ctx, const struct fetch_result *slot) {
  if (!slot->metadata) {
    return slot->too_large ? JS_ThrowRangeError(ctx, "Response exceeds 1 MiB")
                           : JS_ThrowTypeError(ctx, "HTTP transport failed (curl %d)", slot->code);
  }
  JSValue result = JS_NewObject(ctx);
  if (!JS_IsException(result) &&
      (JS_SetPropertyStr(ctx, result, "metadata", JS_NewString(ctx, slot->metadata)) < 0 ||
       JS_SetPropertyStr(ctx, result, "bytes", JS_NewArrayBufferCopy(ctx, (uint8_t *)slot->body, slot->length)) < 0)) {
    JS_FreeValue(ctx, result);
    return JS_EXCEPTION;
  }
  return result;
}

JSValue js_fetch_text(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv) {
  if (argc != 1) return JS_ThrowTypeError(ctx, "Expected an ArrayBuffer");
  size_t         size;
  const uint8_t *bytes = JS_GetArrayBuffer(ctx, &size, argv[0]);
  if (!bytes) return JS_EXCEPTION;
  if (size >= 3 && !memcmp(bytes, "\xef\xbb\xbf", 3)) {
    bytes += 3;
    size -= 3;
  }
  return JS_NewStringLen(ctx, (const char *)bytes, size);
}

void http_pump(JSContext *ctx) {
  fetch_abandon(NULL);
  for (size_t i = 0; i < sizeof(fetch_slots) / sizeof(*fetch_slots); i++) {
    struct fetch_result *slot = &fetch_slots[i];
    if (slot->owner != ctx || !atomic_load(&slot->done)) continue;
    JSValue value = fetch_response(ctx, slot);
    int failed = JS_IsException(value);
    if (failed) value = JS_GetException(ctx);
    JSValue result = JS_Call(ctx, failed ? slot->reject : slot->resolve, JS_UNDEFINED, 1, &value);
    if (JS_IsException(result)) log_js_error(ctx);
    JS_FreeValue(ctx, result);
    JS_FreeValue(ctx, value);
    JS_FreeValue(ctx, slot->resolve);
    JS_FreeValue(ctx, slot->reject);
    fetch_clear(slot);
  }
}
