#include "backend_job.h"

#include <Arduino.h>
#include <atomic>

#include "app/app_state.h"
#include "app/backend_switch.h"
#include "hardware/sd_logger.h"
#include "services/backend_api.h"
#include "services/backend_http.h"
#include "services/http_progress.h"
#include "web/web_jobs.h"

// Reserve the stack in internal RAM once. An HTTPS connection without a
// cached session can need nearly 14 KiB of stack for its handshake.
#define BACKEND_JOB_STACK_BYTES   16384
#define BACKEND_JOB_PRIORITY      1
#define BACKEND_JOB_CORE          0

// The same allocator the lookup path uses: the inventory goes into PSRAM,
// not into the 320 kB the rest of the firmware shares. Static, because the
// document outlives every function that touches it.
struct SpiRamAllocator : ArduinoJson::Allocator {
  void* allocate(size_t n) override {
    return psramFound() ? heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : malloc(n);
  }
  void  deallocate(void* p) override { heap_caps_free(p); }
  void* reallocate(void* p, size_t n) override {
    return psramFound() ? heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : realloc(p, n);
  }
};

static SpiRamAllocator            s_alloc;
static JsonDocument               s_doc(&s_alloc);
static JsonDocument               s_filter(&s_alloc);
static bool                       s_has_filter = false;
static std::atomic<BackendJobState> s_state{BJS_IDLE};
static volatile size_t            s_bytes = 0;
static BackendListResult          s_res;
static BackendRead                s_read = nullptr;
static uint32_t                   s_timeout_ms = 0;
static uint32_t                   s_retry_pause_ms = 0;
// The address as it was when the job started. A host change on the loop
// rewrites cfg_spoolman_base, and this task must not read it half written; the
// generation then drops whatever came back.
static char                       s_base[sizeof(cfg_spoolman_base)] = "";
alignas(portBYTE_ALIGNMENT) static StackType_t s_stack[BACKEND_JOB_STACK_BYTES / sizeof(StackType_t)];
static StaticTask_t s_tcb;
static TaskHandle_t s_worker = nullptr;
static BackendWait s_wait = BackendWait::None;
static bool s_memoryDeferred = false;
static bool s_loggedWait = false;
static uint32_t s_lastAttempt = 0;
static uint32_t s_lastWaitLog = 0;

ArduinoJson::Allocator* backendJobJsonAllocator() { return &s_alloc; }

BackendMemory backendJobMemory() {
  constexpr uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  constexpr uint32_t psram = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
  return {heap_caps_get_free_size(internal), heap_caps_get_largest_free_block(internal),
          heap_caps_get_free_size(psram), heap_caps_get_largest_free_block(psram), psramFound()};
}

bool backendJobMemoryReady(const char* base, BackendWork work) {
  return backendMemoryFits(backendJobMemory(), work, backendUrlIsHttps(base));
}

static bool transientParseError(const DeserializationError& e) {
  return e == DeserializationError::IncompleteInput ||
         e == DeserializationError::EmptyInput;
}

// The retry rules of the lookup, carried over as they were: another try after
// an HTTP error or a stream that broke off, none after a parse error that
// would only repeat itself.
static void runList() {
  const uint32_t t0 = millis();
  JsonDocument* filter = s_has_filter ? &s_filter : nullptr;
  for (uint8_t attempt = 1; attempt <= s_res.attempts; attempt++) {
    if (attempt > 1) {
      logSDf("Backend job: retry attempt %d (prev err=%s)", attempt, s_res.err.c_str());
      delay(s_retry_pause_ms);     // a task delay on this core, the loop runs on
      s_doc.clear();
      s_bytes = 0;
    }
    if (!backendJobMemoryReady(s_base, BackendWork::Inventory)) {
      s_res.code = backendInsufficientMemory;
      s_res.gave_up = true;
      break;
    }
    s_res.err  = DeserializationError::Ok;
    s_res.code = backendGetSpoolListJson(s_base, s_res.archived, s_doc,
                                         s_timeout_ms, filter, &s_res.err,
                                         s_res.archived_only);
    // Right after the call, before anything else can ask for a list: the flag
    // is the backend layer's, and it is what makes a short list no answer.
    s_res.partial = backendLastListPartial();
    if (s_res.code != 200) {
      logSDf("Backend job: HTTP error %d (attempt %d)", s_res.code, attempt);
      if (attempt == s_res.attempts) { s_res.gave_up = true; break; }
      if (s_res.code == -2 && !transientParseError(s_res.err)) break;
      continue;
    }
    if (!s_res.err) break;
    if (!transientParseError(s_res.err)) break;
  }
  s_res.ms = millis() - t0;
}

static void backendJobTask(void* arg) {
  (void)arg;
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (s_state.load() != BJS_RUNNING) continue;
    httpCountBytesInto(&s_bytes);
    if (s_read) {
      const uint32_t start = millis();
      s_read(s_doc, s_res);
      s_res.ms = millis() - start;
    } else {
      runList();
    }
    httpCountBytesInto(nullptr);
    logSDf("Backend job: %s%s done in %lu ms, code=%d err=%s partial=%d, %u bytes, stack left %u",
           s_read ? "read" : "list",
           s_res.archived_only ? " of the archive" : s_res.archived ? " with archive" : "",
           (unsigned long)s_res.ms, s_res.code, s_res.err.c_str(), (int)s_res.partial,
           (unsigned)s_bytes, (unsigned)uxTaskGetStackHighWaterMark(nullptr));
    s_state.store(BJS_DONE);
  }
}

void backendJobBegin() {
  if (s_worker) return;
  s_worker = xTaskCreateStaticPinnedToCore(backendJobTask, "backendjob", BACKEND_JOB_STACK_BYTES,
                                          nullptr, BACKEND_JOB_PRIORITY, s_stack, &s_tcb, BACKEND_JOB_CORE);
  if (!s_worker) logSD("Backend job: worker creation failed");
  else logSD("Backend job: permanent worker started, internal stack 16384 bytes");
}

const char* backendJobWaitText(BackendWait reason) {
  switch (reason) {
    case BackendWait::Slot: return "slot busy";
    case BackendWait::Memory: return "insufficient memory";
    case BackendWait::Worker: return "worker unavailable";
    case BackendWait::None: return "no deferral";
  }
  return "unknown";
}

BackendWait backendJobWaitReason() {
  if (!s_worker) return BackendWait::Worker;
  if (backendListBusy() || s_state.load() != BJS_IDLE) return BackendWait::Slot;
  return s_wait == BackendWait::Memory ? s_wait : BackendWait::None;
}

static bool canStart(const char* base, BackendWork work) {
  s_wait = backendJobWaitReason();
  if (s_wait == BackendWait::Slot || s_wait == BackendWait::Worker) return false;
  const uint32_t now = millis();
  if (s_memoryDeferred && !backendElapsed(now, s_lastAttempt, backendRetryMs)) return false;
  const auto memory = backendJobMemory();
  const bool tls = backendUrlIsHttps(base);
  s_lastAttempt = now;
  s_memoryDeferred = !backendMemoryFits(memory, work, tls);
  s_wait = s_memoryDeferred ? BackendWait::Memory : BackendWait::None;
  if (s_memoryDeferred) {
    if (!s_loggedWait || backendElapsed(now, s_lastWaitLog, backendLogIntervalMs)) {
      s_loggedWait = true;
      s_lastWaitLog = now;
      logSDf("Backend job: waiting for memory (%s %s), internal=%u largest=%u PSRAM=%u largest=%u",
             tls ? "HTTPS" : "HTTP", work == BackendWork::Inventory ? "inventory" : "lookup",
             (unsigned)memory.internalFree, (unsigned)memory.internalLargest,
             (unsigned)memory.psramFree, (unsigned)memory.psramLargest);
    }
    return false;
  }
  return true;
}

static bool launch() {
  s_state.store(BJS_RUNNING);
  xTaskNotifyGive(s_worker);
  return true;
}

bool backendJobStartRead(const char* base, BackendRead read) {
  if (!canStart(base, BackendWork::Lookup)) return false;
  s_doc.clear();
  s_res = {};
  s_res.gen = backendGeneration();
  s_res.attempts = 1;
  s_bytes = 0;
  s_read = read;
  return launch();
}

bool backendJobStartList(bool allow_archived, const JsonDocument* filter,
                         uint32_t timeout_ms, uint8_t attempts,
                         uint32_t retry_pause_ms, bool archived_only) {
  if (!canStart(cfg_spoolman_base, BackendWork::Inventory)) return false;
  s_read = nullptr;
  s_doc.clear();
  s_filter.clear();
  s_has_filter = (filter != nullptr);
  if (filter) s_filter.set(filter->as<JsonVariantConst>());
  if (s_filter.overflowed()) {
    s_filter.clear();
    s_wait = BackendWait::Memory;
    return false;
  }
  s_res.code     = 0;
  s_res.err      = DeserializationError::Ok;
  s_res.partial  = false;
  s_res.gave_up  = false;
  s_res.archived = allow_archived;
  s_res.archived_only = archived_only;
  s_res.attempts = attempts ? attempts : 1;
  s_res.gen      = backendGeneration();
  s_res.ms       = 0;
  s_timeout_ms     = timeout_ms;
  s_retry_pause_ms = retry_pause_ms;
  snprintf(s_base, sizeof(s_base), "%s", cfg_spoolman_base);
  s_bytes = 0;

  return launch();
}

BackendJobState backendJobState() { return s_state.load(); }

bool backendListBusy() {
  return s_state.load() == BJS_RUNNING ||
         (webJobState() == WJS_RUNNING && webJobKind() == WJ_SPOOLS);
}

size_t backendJobBytes() { return s_bytes; }

const BackendListResult& backendJobResult() { return s_res; }
JsonDocument&            backendJobDoc()    { return s_doc; }

void backendJobTake() {
  if (s_state.load() != BJS_DONE) return;
  s_doc.clear();
  // clear() keeps the pool it grew into; shrinking hands the PSRAM back, which
  // the fetch by id after an archived match wants.
  s_doc.shrinkToFit();
  s_filter.clear();
  s_filter.shrinkToFit();
  s_state.store(BJS_IDLE);
}
