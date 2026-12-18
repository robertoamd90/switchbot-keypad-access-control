// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_ACCESS_H
#define SKAC_ACCESS_H
#include "skac_config.h"

#define SKAC_MAX_KEYPADS 4u
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#ifndef SKAC_CREDENTIAL_CAPACITY
#if defined(CONFIG_IDF_TARGET_ESP32C3)
#define SKAC_CREDENTIAL_CAPACITY 64u
#else
#define SKAC_CREDENTIAL_CAPACITY 128u
#endif
#endif
// Personal credentials plus one Lock button credential per keypad.
#define SKAC_MAX_CREDENTIALS (SKAC_CREDENTIAL_CAPACITY + SKAC_MAX_KEYPADS)
#define SKAC_MAX_ACTIONS 32u
// ADR-045: shared access profiles replace per-credential rules.
#define SKAC_PROFILES 16u
#define SKAC_PROFILE_NAME_SIZE 24u
// A credential (never the Lock button) that follows its keypad's Default access.
#define SKAC_PROFILE_DEFAULT 0xFFu
#define SKAC_RULE_ACTIONS 4u // actions per profile: one profile plans one event
// Generic caller buffer size used by tests and tools; an event plans at most
// SKAC_RULE_ACTIONS entries.
#define SKAC_PLAN_ACTIONS 128u
#define SKAC_CREDENTIAL_LABEL_SIZE 48u
// Phase B (ADR-041): fixed schedule slots, referenced by credentials as 1..4.
#define SKAC_SCHEDULES 4u
#define SKAC_SCHEDULE_WINDOWS 4u
#define SKAC_SCHEDULE_NAME_SIZE 24u
#define SKAC_MINUTES_PER_DAY 1440u

typedef enum { SKAC_METHOD_NONE = 0, SKAC_METHOD_PIN = 1,
    SKAC_METHOD_FINGERPRINT = 2, SKAC_METHOD_NFC = 3 } skac_method_t;
typedef enum { SKAC_EVENT_CREDENTIAL = 1, SKAC_EVENT_LOCK = 2 } skac_event_kind_t;
typedef struct { uint64_t boot; uint64_t sequence; } skac_event_id_t;
typedef struct {
    uint64_t keypad;
    uint64_t pairing_generation;
    skac_method_t method;
    uint32_t device_reference;
} skac_credential_key_t;
// A keypad's Lock button is the credential with method NONE and reference 0:
// it has the same enable, profile and single-use semantics.
typedef struct {
    uint32_t id;
    skac_credential_key_t key;
    uint32_t identity_id; // optional logical grouping, never an authorization key
    bool enabled;
    uint8_t profile;  // 0: none (no_rule); 1..SKAC_PROFILES: profile slot; SKAC_PROFILE_DEFAULT
    bool single_use;  // disabled persistently after its first allowed access
    char label[SKAC_CREDENTIAL_LABEL_SIZE];
} skac_credential_t;
_Static_assert(sizeof(skac_credential_t) == 88, "profile reference uses credential padding");
// Weekly window: days bit 0 Monday .. bit 6 Sunday; minutes of the local day.
// end < start crosses midnight and belongs to its start day.
typedef struct { uint8_t days; uint16_t start, end; } skac_window_t;
typedef struct {
    uint8_t window_count; // 0: unused slot
    char name[SKAC_SCHEDULE_NAME_SIZE];
    skac_window_t windows[SKAC_SCHEDULE_WINDOWS];
} skac_schedule_t;
// Per-assignment condition, 2 bits per rule action slot (ADR-041).
typedef enum { SKAC_CONDITION_OK = 0, SKAC_CONDITION_KO = 1, SKAC_CONDITION_ALWAYS = 2 } skac_condition_t;
#define SKAC_RULE_CONDITION(rule, slot) ((skac_condition_t)(((rule)->conditions >> (2u * (slot))) & 3u))
typedef enum {
    SKAC_ACTION_PULSE = 1, SKAC_ACTION_SET_ACTIVE = 2,
    SKAC_ACTION_SET_INACTIVE = 3, SKAC_ACTION_MQTT = 4,
    SKAC_ACTION_TOGGLE = 5, SKAC_ACTION_HTTP = 6
} skac_action_kind_t;
typedef enum {
    SKAC_ESCAPE_TEXT = 0,
    SKAC_ESCAPE_JSON = 1
} skac_escape_mode_t;
typedef struct {
    uint32_t id;
    skac_action_kind_t kind;
    union {
        uint8_t output_index; // logical output handle, never a GPIO number
        uint8_t escape_mode;  // SKAC_ESCAPE_TEXT (0) or SKAC_ESCAPE_JSON (1) for HTTP/MQTT
    };
    bool disabled; // default false preserves existing active actions
    union {
        uint16_t mqtt_reference;
        uint16_t http_reference;
    }; // nonzero provider reference for the selected network action
    uint32_t pulse_ms; // required only for PULSE; otherwise zero
} skac_action_t;
// ADR-045 access profile, shared by credentials and Default access. A slot
// with an empty name is unused and all zero. Persistence is field by field.
typedef struct {
    char name[SKAC_PROFILE_NAME_SIZE];
    uint32_t action_ids[SKAC_RULE_ACTIONS];
    uint8_t action_count;
    uint8_t conditions; // SKAC_RULE_CONDITION per action slot; zero is OK only
    uint8_t schedule;   // 0: always valid; 1..SKAC_SCHEDULES: schedule slot
} skac_profile_t;
_Static_assert(sizeof(skac_profile_t) == 44, "profile record layout");
// Default access method filter bits: 1 << skac_method_t.
#define SKAC_METHOD_BIT(method) (1u << (unsigned)(method))
#define SKAC_DEFAULT_METHODS (SKAC_METHOD_BIT(SKAC_METHOD_PIN) | \
    SKAC_METHOD_BIT(SKAC_METHOD_FINGERPRINT) | SKAC_METHOD_BIT(SKAC_METHOD_NFC))
// Default access of one keypad: credentials without their own entry use
// `profile` when their method bit is set. keypad 0 marks an unused slot.
typedef struct {
    uint64_t keypad;
    uint8_t profile; // 0: off
    uint8_t methods; // subset of SKAC_DEFAULT_METHODS
} skac_default_access_t;
typedef struct {
    uint64_t hardware_generation; // binds logical output indices to one hardware snapshot
    uint16_t credential_count;
    uint8_t action_count, output_count;
    skac_credential_t credentials[SKAC_MAX_CREDENTIALS];
    skac_action_t actions[SKAC_MAX_ACTIONS];
    skac_profile_t profiles[SKAC_PROFILES];
    skac_default_access_t defaults[SKAC_MAX_KEYPADS];
    skac_schedule_t schedules[SKAC_SCHEDULES];
} skac_access_policy_t;
typedef enum {
    SKAC_DENY_INVALID = 0, SKAC_DECISION_ALLOW, SKAC_DENY_UNVERIFIED,
    SKAC_DENY_WRONG_DEVICE, SKAC_DENY_STALE_EVENT, SKAC_DENY_UNKNOWN_CREDENTIAL,
    SKAC_DENY_DISABLED_CREDENTIAL, SKAC_DENY_NO_RULE,
    SKAC_DENY_OUTSIDE_SCHEDULE, SKAC_DENY_NO_CLOCK,
    SKAC_DENY_KEYPAD_SUSPENDED // set by the manager: the event is recorded, nothing runs
} skac_decision_t;
// Verified denials of a known credential: only these may carry KO/ALWAYS actions.
static inline bool skac_decision_known_denial(skac_decision_t d)
{
    return d == SKAC_DENY_DISABLED_CREDENTIAL || d == SKAC_DENY_OUTSIDE_SCHEDULE ||
           d == SKAC_DENY_NO_CLOCK;
}
// rule_id is the planning profile slot (1..SKAC_PROFILES), or UINT32_MAX for Manual Test.
typedef struct { uint32_t rule_id; skac_action_t action; } skac_planned_action_t;
typedef struct {
    skac_event_id_t event_id;
    uint64_t policy_revision;
    uint64_t hardware_generation;
    skac_decision_t decision;
    uint32_t credential_id; // 0 when Default access planned the event
    uint8_t profile;        // planning profile slot, 0 when none
    bool default_access;    // the credential had no entry; its keypad's default applied
    uint16_t count;
    // Caller-owned entries sized by the caller's contract (ADR-041): generic
    // core 128, native event SKAC_RULE_ACTIONS, Manual Test 1. A plan that would
    // exceed capacity is zeroed and denied before any effect.
    uint16_t capacity;
    skac_planned_action_t *actions;
} skac_action_plan_t;
// Designated-initializer helper: skac_action_plan_t p = {SKAC_PLAN_BUFFER(entries)};
#define SKAC_PLAN_BUFFER(entries) .capacity = (uint16_t)(sizeof(entries) / sizeof((entries)[0])), \
    .actions = (entries)
// Public event data has NO caller-settable validation flag. Verification envelope
// construction belongs only to the internal protocol security boundary.
typedef struct {
    skac_event_id_t id;
    skac_credential_key_t credential;
    skac_event_kind_t kind;
    uint64_t session_generation;
    uint64_t monotonic_ms;
    bool wall_time_available;
    int64_t wall_time_ms;
} skac_event_data_t;
typedef struct skac_verified_event skac_verified_event_t;
typedef struct {
    uint64_t boot_id, keypad, pairing_generation, revision;
    uint64_t last_sequence, last_monotonic_ms;
    uint8_t keypad_count;
    struct { uint64_t keypad, generation; } keypads[SKAC_MAX_KEYPADS];
    skac_access_policy_t policy;
} skac_access_t;

// Caller-owned fixed memory, single task ownership. No allocation, I/O or actions.
// Keep the core in static/owned storage, not a small firmware task stack.
skac_result_t skac_access_init(skac_access_t *core, uint64_t boot_id,
                               uint64_t keypad, uint64_t pairing_generation);
skac_result_t skac_access_policy_validate(const skac_access_policy_t *policy);
skac_result_t skac_access_apply(skac_access_t *core,
    const skac_access_policy_t *policy, uint64_t expected_revision);
// Add a keypad or advance its generation, invalidating only its credentials and
// Default access. Other keypads, profiles and actions remain intact. Single owner; bounded.
skac_result_t skac_access_bind_keypad(skac_access_t *core, uint64_t keypad,
    uint64_t generation, uint64_t expected_revision);
// Legacy single-keypad reset: clears all bindings and credential/rule mappings on re-pairing, without resetting ingress
// high-water marks. A reset must supply a new pairing generation.
skac_result_t skac_access_rebind(skac_access_t *core, uint64_t keypad,
    uint64_t pairing_generation, uint64_t expected_revision);
// One profile plans an event: the credential's own, or the keypad's Default
// access for a credential without an entry (ADR-045). ALLOW plans hold the
// OK/ALWAYS assignments. Known denials (disabled, outside schedule, no clock)
// hold only KO/ALWAYS assignments; every other denial returns a zero-action plan. Old entries are always zeroed and
// out->actions/capacity are kept. Schedules use localtime_r with the process TZ.
// This only plans actions; it cannot touch GPIO, MQTT, HTTP, network or storage.
skac_decision_t skac_access_evaluate(skac_access_t *core,
    const skac_verified_event_t *event, skac_action_plan_t *out);
#endif
