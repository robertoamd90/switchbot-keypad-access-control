// SPDX-License-Identifier: GPL-3.0-only
// Host-synthetic diagnostic for stability finding #3: GPIO pulse deadline
// latency while HTTP readers and configuration edits contend for the local
// access mutex. Outputs are simulated; no driver, NVS or network is touched.
// Timing values are host measurements, never native ESP32/C3 evidence.
#include "access_snapshot.h"
#include "access_view.h"
#include "mqtt_manager.h"
#include "skac_executor.h"
#include "skac_hardware.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "maximum_profile.h"

#define PIN(n) (UINT64_C(1) << (n))
#define TICK_US 10000u      // CONFIG_FREERTOS_HZ=100: worker waits one tick
#define PULSE_MS 40u
#define PULSE_OUTPUT 1u     // maximum_profile disables output 0
#define MAX_SAMPLES 4096u

typedef struct { double v[MAX_SAMPLES]; size_t n; } samples_t;
static void add(samples_t *s, double value) { if (s->n < MAX_SAMPLES) s->v[s->n++] = value; }
static int cmp(const void *a, const void *b)
{ const double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static double pct(samples_t *s, double p)
{
    if (!s->n) return 0;
    qsort(s->v, s->n, sizeof(s->v[0]), cmp);
    size_t i = (size_t)(p * (double)(s->n - 1) + 0.5);
    return s->v[i];
}
static void report(const char *scenario, const char *metric, samples_t *s)
{
    printf("host-synthetic %-10s %-22s n=%4zu p50=%9.1f p95=%9.1f max=%9.1f us\n",
           scenario, metric, s->n, pct(s, .50), pct(s, .95), s->n ? s->v[s->n - 1] : 0.0);
}
static uint64_t mono_us(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}
static void sleep_us(uint64_t us)
{
    struct timespec t = {.tv_sec = (time_t)(us / 1000000u), .tv_nsec = (long)(us % 1000000u) * 1000};
    while (nanosleep(&t, &t) != 0) {}
}

// Shared state guarded by `lock`, mirroring app.mutex/app.settings/app.executor.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER, stats_lock = PTHREAD_MUTEX_INITIALIZER;
static access_settings_t live;
static skac_executor_t executor;
static skac_hardware_policy_t policy;
static uint64_t base_us, sequence, inject_hold_us;
static bool in_tick, levels[SKAC_MAX_OUTPUTS];
static volatile bool stop;
static samples_t lateness, worker_wait, reader_hold, editor_hold, view_hold;
static unsigned pulses_started, pulses_finished;

static uint64_t now_ms(void) { return (mono_us() - base_us) / 1000u; }
// FreeRTOS hands a released mutex to its highest-priority waiter: local-access
// (priority 6) precedes httpd (5) and other lower-priority holders. pthread
// mutexes do not, so lower-priority simulated tasks defer to a waiting worker.
static int worker_waiting;
static void lock_low_priority(void)
{
    for (;;) {
        while (__atomic_load_n(&worker_waiting, __ATOMIC_ACQUIRE)) sleep_us(20);
        pthread_mutex_lock(&lock);
        if (!__atomic_load_n(&worker_waiting, __ATOMIC_ACQUIRE)) return;
        pthread_mutex_unlock(&lock);
    }
}
static void lock_worker(void)
{
    __atomic_store_n(&worker_waiting, 1, __ATOMIC_RELEASE);
    pthread_mutex_lock(&lock);
    __atomic_store_n(&worker_waiting, 0, __ATOMIC_RELEASE);
}
static bool write_output(void *context, uint8_t output, bool active)
{
    (void)context;
    // Pulse expiry: called by skac_executor_tick with the deadline still set.
    if (in_tick && output == PULSE_OUTPUT && !active && levels[output]) {
        const double late = (double)(mono_us() - base_us) -
                            (double)executor.outputs[output].pulse_deadline_ms * 1000.0;
        pthread_mutex_lock(&stats_lock); add(&lateness, late); ++pulses_finished; pthread_mutex_unlock(&stats_lock);
    }
    levels[output] = active;
    return true;
}
static bool enqueue(void *c, uint16_t r, skac_event_id_t e, uint64_t v) { (void)c; (void)r; (void)e; (void)v; return true; }
static const skac_action_providers_t providers = {.write_output = write_output, .enqueue_mqtt = enqueue};

// Link stubs required by access_view.c. Only the config-only capture path is used.
static samples_t *hold_sink;
uint32_t access_manager_consumed_locked(void) { return 0; }
bool access_manager_read(bool (*reader)(const access_settings_t *, void *), void *context)
{
    lock_low_priority();
    const uint64_t start = mono_us();
    const bool ok = reader(&live, context);
    if (inject_hold_us) sleep_us(inject_hold_us);
    const double held = (double)(mono_us() - start);
    pthread_mutex_unlock(&lock);
    pthread_mutex_lock(&stats_lock); add(hold_sink, held); pthread_mutex_unlock(&stats_lock);
    return ok;
}
bool access_manager_observed_at(size_t index, access_observed_t *out) { (void)index; (void)out; return false; }
bool access_manager_status_write(access_json_callback_t write, void *ctx) { (void)write; (void)ctx; return false; }
int64_t esp_timer_get_time(void) { return (int64_t)mono_us(); }
mqtt_status_t mqtt_get_status(void) { return MQTT_STATUS_DISABLED; }
const char *mqtt_status_str(mqtt_status_t value) { (void)value; return "disabled"; }
skac_hardware_policy_t skac_hardware_native_policy(uint64_t exposed, uint64_t reserved, bool configured)
{
    return (skac_hardware_policy_t){.target = SKAC_TARGET_ESP32, .valid_gpio_mask = PIN(40) - 1,
        .output_gpio_mask = PIN(34) - 1, .module_declared_mask = exposed,
        .extra_reserved_mask = reserved, .module_confirmed = configured};
}
static bool discard(const char *data, size_t size, void *context)
{ (void)data; *(size_t *)context += size; return true; }

static cJSON *edit_command(bool maximum)
{
    cJSON *c = cJSON_Parse(maximum
        ? "{\"op\":\"action\",\"id\":32,\"name\":\"Synthetic update\",\"kind\":\"mqtt\",\"topic\":\"public/test\",\"payload\":\"fixture\"}"
        : "{\"op\":\"action\",\"id\":0,\"name\":\"Synthetic\",\"kind\":\"mqtt\",\"topic\":\"public/test\",\"payload\":\"fixture\"}");
    assert(c); return c;
}
static void load_profile(bool maximum)
{
    if (maximum) maximum_profile(&live, SKAC_TARGET_ESP32);
    else access_settings_init(&live, SKAC_TARGET_ESP32);
    assert(access_settings_validate(&live) == SKAC_OK);
    policy = skac_hardware_native_policy(live.board.gpio, live.board.reserved_gpio, live.board.configured);
    assert(skac_hardware_validate(&live.hardware, &policy, NULL) == SKAC_OK);
    memset(levels, 0, sizeof(levels));
    assert(skac_executor_init(&executor, 99) == SKAC_OK);
    assert(skac_executor_configure(&executor, &live.hardware, &policy, 1, &providers) == SKAC_OK);
    assert(skac_executor_arm(&executor) == SKAC_OK);
}
// change_settings fragmented path: everything between take and give at the preview.
static void fragmented_preview(const cJSON *command, access_snapshot_t *before, access_snapshot_t *after)
{
    uint8_t runtime[offsetof(skac_access_t, policy)];
    const char *error = NULL;
    assert(access_snapshot_capture(before, &live));
    memcpy(runtime, &live.core, sizeof(runtime));
    assert(access_settings_edit(&live, command, &error) == SKAC_OK);
    skac_hardware_policy_t h = skac_hardware_native_policy(live.board.gpio, live.board.reserved_gpio, live.board.configured);
    assert(skac_hardware_validate(&live.hardware, &h, NULL) == SKAC_OK);
    assert(access_snapshot_capture(after, &live));
    assert(access_snapshot_restore(before, SKAC_TARGET_ESP32, &live));
    memcpy(&live.core, runtime, sizeof(runtime));
}
// Second critical section of both edit paths: restore/apply_settings with the executor.
static void commit_apply(const access_snapshot_t *after)
{
    uint8_t runtime[offsetof(skac_access_t, policy)];
    memcpy(runtime, &live.core, sizeof(runtime));
    assert(access_snapshot_restore(after, SKAC_TARGET_ESP32, &live));
    memcpy(&live.core, runtime, sizeof(runtime));
    skac_hardware_policy_t h = skac_hardware_native_policy(live.board.gpio, live.board.reserved_gpio, live.board.configured);
    assert(access_settings_validate(&live) == SKAC_OK);
    assert(skac_hardware_validate(&live.hardware, &h, NULL) == SKAC_OK);
    assert(skac_executor_reconfigure(&executor, &live.hardware, &h, executor.policy_revision + 1u, &providers) == SKAC_OK);
}

// Part 1: isolated cost of each production payload executed while app.mutex is held.
static void payload_costs(bool maximum)
{
    const char *name = maximum ? "maximum" : "empty";
    enum { N = 300 };
    samples_t *copy = calloc(1, sizeof(samples_t)), *preview = calloc(1, sizeof(samples_t)),
              *apply = calloc(1, sizeof(samples_t)), *tick = calloc(1, sizeof(samples_t));
    assert(copy && preview && apply && tick);
    load_profile(maximum);
    cJSON *command = edit_command(maximum);
    memset(&view_hold, 0, sizeof(view_hold)); hold_sink = &view_hold;
    size_t bytes = 0, images = 0;
    access_settings_t *candidate = malloc(sizeof(*candidate));
    assert(candidate);
    for (unsigned i = 0; i < N; i++) {
        bytes = 0;
        assert(access_view_write(discard, &bytes, true));
        uint64_t t = mono_us(); *candidate = live; add(copy, (double)(mono_us() - t));
        access_snapshot_t before = {0}, after = {0};
        t = mono_us(); fragmented_preview(command, &before, &after); add(preview, (double)(mono_us() - t));
        images = before.size + after.size;
        t = mono_us(); commit_apply(&after); add(apply, (double)(mono_us() - t));
        // Return to the original profile so every iteration measures the same preview.
        assert(access_snapshot_restore(&before, SKAC_TARGET_ESP32, &live));
        access_snapshot_free(&before); access_snapshot_free(&after);
        t = mono_us(); assert(skac_executor_tick(&executor, now_ms()) == SKAC_OK); add(tick, (double)(mono_us() - t));
    }
    printf("host-synthetic %-10s sizeof(access_settings_t)=%zu view_json=%zuB preview_images=%zuB\n",
           name, sizeof(access_settings_t), bytes, images);
    report(name, "GET view capture", &view_hold);
    report(name, "dense candidate copy", copy);
    report(name, "fragmented preview", preview);
    report(name, "commit/apply", apply);
    report(name, "executor tick", tick);
    assert(bytes > 0 && !executor.fault);
    free(candidate); cJSON_Delete(command); free(copy); free(preview); free(apply); free(tick);
}

// Part 2: concurrent simulation mirroring access_manager worker() on a 100 Hz tick.
static void *worker(void *arg)
{
    (void)arg;
    uint64_t next_tick = mono_us() + TICK_US, event_at = 0;
    bool pulse_idle = true;
    while (!stop) {
        if (pulse_idle && !event_at)
            event_at = mono_us() + (uint64_t)(rand() % 15000); // keypad event at a random phase
        const uint64_t wake = event_at && event_at < next_tick ? event_at : next_tick;
        const uint64_t current = mono_us();
        if (wake > current) sleep_us(wake - current);
        if (mono_us() >= next_tick) next_tick += TICK_US * ((mono_us() - next_tick) / TICK_US + 1u);
        uint64_t t = mono_us();
        if (event_at && t >= event_at) { // process(): submit the authorized pulse
            event_at = 0;
            skac_planned_action_t plan_e[SKAC_PLAN_ACTIONS];skac_action_plan_t plan={SKAC_PLAN_BUFFER(plan_e),.event_id = {.boot = 99, .sequence = ++sequence},
                .decision = SKAC_DECISION_ALLOW, .count = 1};
            plan.actions[0] = (skac_planned_action_t){.rule_id = 1,
                .action = {.id = 1, .kind = SKAC_ACTION_PULSE, .output_index = PULSE_OUTPUT, .pulse_ms = PULSE_MS}};
            skac_action_outcome_t r_o[SKAC_PLAN_ACTIONS];skac_execution_report_t r={SKAC_REPORT_BUFFER(r_o)};
            lock_worker();
            plan.policy_revision = executor.policy_revision;
            plan.hardware_generation = executor.config.generation;
            assert(skac_executor_submit(&executor, &plan, now_ms(), &r) == SKAC_OK);
            pthread_mutex_unlock(&lock);
            ++pulses_started;
            t = mono_us();
        }
        lock_worker();
        const double waited = (double)(mono_us() - t);
        in_tick = true;
        assert(skac_executor_tick(&executor, now_ms()) == SKAC_OK);
        in_tick = false;
        pulse_idle = !executor.outputs[PULSE_OUTPUT].pulse_deadline_ms && !levels[PULSE_OUTPUT];
        pthread_mutex_unlock(&lock);
        pthread_mutex_lock(&stats_lock); add(&worker_wait, waited); pthread_mutex_unlock(&stats_lock);
    }
    return NULL;
}
static void *reader(void *arg)
{
    (void)arg;
    while (!stop) { size_t bytes = 0; assert(access_view_write(discard, &bytes, true)); sleep_us(2000); }
    return NULL;
}
static void *editor(void *arg)
{
    const cJSON *command = arg;
    while (!stop) {
        access_snapshot_t before = {0}, after = {0};
        lock_low_priority();
        uint64_t t = mono_us();
        fragmented_preview(command, &before, &after);
        if (inject_hold_us) sleep_us(inject_hold_us);
        double held = (double)(mono_us() - t);
        pthread_mutex_unlock(&lock);
        pthread_mutex_lock(&stats_lock); add(&editor_hold, held); pthread_mutex_unlock(&stats_lock);
        sleep_us(20000); // NVS persistence runs outside the mutex
        lock_low_priority();
        t = mono_us();
        commit_apply(&after);
        assert(access_snapshot_restore(&before, SKAC_TARGET_ESP32, &live)); // keep the profile stable
        held = (double)(mono_us() - t);
        pthread_mutex_unlock(&lock);
        pthread_mutex_lock(&stats_lock); add(&editor_hold, held); pthread_mutex_unlock(&stats_lock);
        access_snapshot_free(&before); access_snapshot_free(&after);
        sleep_us(30000);
    }
    return NULL;
}
static void simulate(const char *name, unsigned readers, bool edits, uint64_t injected_us, unsigned ms)
{
    load_profile(true);
    memset(&lateness, 0, sizeof(lateness)); memset(&worker_wait, 0, sizeof(worker_wait));
    memset(&reader_hold, 0, sizeof(reader_hold)); memset(&editor_hold, 0, sizeof(editor_hold));
    hold_sink = &reader_hold; inject_hold_us = injected_us;
    pulses_started = pulses_finished = 0; stop = false; base_us = mono_us();
    cJSON *command = edit_command(true);
    pthread_t w, r[2], e;
    assert(readers <= 2);
    assert(!pthread_create(&w, NULL, worker, NULL));
    for (unsigned i = 0; i < readers; i++) assert(!pthread_create(&r[i], NULL, reader, NULL));
    if (edits) assert(!pthread_create(&e, NULL, editor, command));
    sleep_us((uint64_t)ms * 1000u);
    stop = true;
    assert(!pthread_join(w, NULL));
    for (unsigned i = 0; i < readers; i++) assert(!pthread_join(r[i], NULL));
    if (edits) assert(!pthread_join(e, NULL));
    printf("host-synthetic %-10s pulses started=%u expired=%u (pulse %u ms, tick %u us, injected hold %llu us)\n",
           name, pulses_started, pulses_finished, PULSE_MS, TICK_US, (unsigned long long)injected_us);
    report(name, "pulse lateness", &lateness);
    report(name, "worker mutex wait", &worker_wait);
    if (readers) report(name, "reader hold", &reader_hold);
    if (edits) report(name, "editor hold", &editor_hold);
    // Diagnostic only: deterministic sanity, no host-speed timing thresholds.
    assert(pulses_finished > 0 && !executor.fault && executor.armed);
    // Concurrent unrelated edits reconfigure the executor; every pulse except
    // the one possibly in flight at stop must still end at its own deadline.
    assert(pulses_finished + 1u >= pulses_started);
    assert(!executor.outputs[0].active); // disabled output never driven by the simulation
    cJSON_Delete(command); inject_hold_us = 0;
}

int main(int argc, char **argv)
{
    const unsigned ms = argc > 1 ? (unsigned)strtoul(argv[1], NULL, 10) : 1200u;
    srand(3);
    payload_costs(false);
    payload_costs(true);
    simulate("idle", 0, false, 0, ms);
    simulate("loaded", 2, true, 0, ms);
    // Model check: artificially lengthened reader/editor holds (stand-in for a
    // slower CPU) show how lateness tracks the longest foreign critical section.
    simulate("inject5ms", 2, true, 5000, ms);
    simulate("inject20ms", 2, true, 20000, ms);
    puts("PASS pulse latency diagnostic: simulated outputs only, host timings are not native evidence");
    return 0;
}
