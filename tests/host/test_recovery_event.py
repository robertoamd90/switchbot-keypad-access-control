#!/usr/bin/env python3
"""Exercise the production recovery event gate with Wi-Fi and mutex mocks."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "components/access_manager/access_manager.c"


def extract_function(source: str, signature: str) -> str:
    start = source.find(signature)
    if start < 0:
        raise AssertionError(f"production function missing: {signature}")
    opening = source.find("{", start)
    depth = 0
    quote = None
    escaped = line_comment = block_comment = False
    index = opening
    while index < len(source):
        ch = source[index]
        nxt = source[index + 1] if index + 1 < len(source) else ""
        if line_comment:
            if ch == "\n":
                line_comment = False
        elif block_comment:
            if ch == "*" and nxt == "/":
                block_comment = False
                index += 1
        elif quote:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == quote:
                quote = None
        elif ch == "/" and nxt == "/":
            line_comment = True
            index += 1
        elif ch == "/" and nxt == "*":
            block_comment = True
            index += 1
        elif ch in ('"', "'"):
            quote = ch
        elif ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return source[start : index + 1]
        index += 1
    raise AssertionError(f"unterminated production function: {signature}")


PRELUDE = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
typedef const char *esp_event_base_t;
typedef void *SemaphoreHandle_t;
#define portMAX_DELAY UINT32_MAX
typedef struct { int button_gpio; } skac_config_t;
typedef struct { skac_config_t hardware; uint32_t revision; } settings_t;
static int mutex_token;
static struct { SemaphoreHandle_t mutex; settings_t settings; bool ready, peripheral_fault; } app;
static unsigned lock_depth, wifi_checks, wifi_starts;
static bool ap_active;
static int xSemaphoreTake(SemaphoreHandle_t mutex,uint32_t timeout){assert(mutex==app.mutex&&timeout==UINT32_MAX);++lock_depth;return 1;}
static int xSemaphoreGive(SemaphoreHandle_t mutex){assert(mutex==app.mutex&&lock_depth==1);--lock_depth;return 1;}
static bool wifi_ap_is_active(void){assert(lock_depth==0);++wifi_checks;return ap_active;}
static int wifi_start_ap(void){assert(lock_depth==0);++wifi_starts;ap_active=true;return 0;}
static void reset_case(void){lock_depth=wifi_checks=wifi_starts=0;ap_active=false;app.mutex=&mutex_token;app.settings.hardware.button_gpio=5;app.settings.revision=17;app.ready=true;app.peripheral_fault=false;}
'''

TESTS = r'''
static void deliver(uint32_t revision){recovery_event_handler(NULL,"recovery",1,&revision);}
static void test_null_and_not_ready_are_dropped(void){reset_case();recovery_event_handler(NULL,"recovery",1,NULL);assert(lock_depth==0&&wifi_checks==0&&wifi_starts==0);app.ready=false;uint32_t rev=17;deliver(rev);assert(lock_depth==0&&wifi_checks==0&&wifi_starts==0);}
static void test_stale_removed_faulted_are_dropped(void){reset_case();deliver(16);assert(wifi_checks==0&&wifi_starts==0&&lock_depth==0);app.settings.hardware.button_gpio=-1;deliver(17);assert(wifi_checks==0&&wifi_starts==0);app.settings.hardware.button_gpio=5;app.peripheral_fault=true;deliver(17);assert(wifi_checks==0&&wifi_starts==0);}
static void test_current_event_starts_outside_mutex_and_active_ap_is_not_restarted(void){reset_case();deliver(17);assert(wifi_checks==1&&wifi_starts==1&&ap_active&&lock_depth==0);deliver(17);assert(wifi_checks==2&&wifi_starts==1&&lock_depth==0);}
int main(void){test_null_and_not_ready_are_dropped();test_stale_removed_faulted_are_dropped();test_current_event_starts_outside_mutex_and_active_ap_is_not_restarted();puts("PASS extracted recovery AP event gating; Wi-Fi calls occur outside app mutex");return 0;}
'''


def main() -> None:
    source = SOURCE.read_text()
    function = extract_function(source, "static void recovery_event_handler(")
    if "xSemaphoreGive(app.mutex);" not in function or function.index("xSemaphoreGive(app.mutex);") > function.index("wifi_ap_is_active()"):
        raise AssertionError("recovery AP query/start must occur after releasing app mutex")
    with tempfile.TemporaryDirectory(prefix="skac-recovery-event-") as tmp:
        c_path = Path(tmp) / "test_recovery_event.c"
        binary = Path(tmp) / "test_recovery_event"
        c_path.write_text(PRELUDE + "\n" + function + "\n" + TESTS)
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                        "-Wshadow", "-Wpedantic", "-fsanitize=address,undefined",
                        "-fno-omit-frame-pointer", str(c_path), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
