#!/usr/bin/env python3
"""Run the extracted single-use consumption against fake NVS and edit lock."""
from pathlib import Path
import subprocess
import tempfile
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_manual_action import extract_function  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "components/access_manager/access_manager.c"
BUILD = ROOT / "build/host"

PRELUDE = r'''
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include "access_settings.h"
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define pdTRUE 1
typedef struct { bool busy; } fake_sem_t;
typedef fake_sem_t *SemaphoreHandle_t;
static int xSemaphoreTake(SemaphoreHandle_t s, uint32_t wait){(void)wait;if(!s||s->busy)return 0;s->busy=true;return pdTRUE;}
static void xSemaphoreGive(SemaphoreHandle_t s){assert(s&&s->busy);s->busy=false;}
typedef uint32_t nvs_handle_t;
static char stored_key[16]; static bool stored, committed, fail_set, fail_commit;
static esp_err_t nvs_set_u8(nvs_handle_t h,const char *key,uint8_t v){assert(h==7&&v==1);if(fail_set)return ESP_FAIL;snprintf(stored_key,sizeof(stored_key),"%s",key);stored=true;return ESP_OK;}
static esp_err_t nvs_commit(nvs_handle_t h){assert(h==7&&stored);if(fail_commit)return ESP_FAIL;committed=true;return ESP_OK;}
static struct { SemaphoreHandle_t edits; access_settings_t settings; nvs_handle_t used; uint32_t consumed; } app;
'''

TESTS = r'''
static fake_sem_t edits;
static void fixture(bool single){
 memset(&app,0,sizeof(app));stored=committed=fail_set=fail_commit=false;edits.busy=false;
 app.edits=&edits;app.used=7;app.settings.revision=41;
 app.settings.core.policy.credential_count=1;
 app.settings.core.policy.credentials[0]=(skac_credential_t){.id=0x1234,.enabled=true,.single_use=single};
}
static skac_action_plan_t plan(void){return (skac_action_plan_t){.credential_id=0x1234,.policy_revision=41,.decision=SKAC_DECISION_ALLOW};}
int main(void){
 skac_action_plan_t p;
 // Ordinary credentials are untouched.
 fixture(false);p=plan();assert(consume_single_use_locked(&p)&&!stored&&app.settings.core.policy.credentials[0].enabled&&p.policy_revision==41);
 // Consumption: durable marker first, then disabled in RAM with a new revision everywhere.
 fixture(true);p=plan();assert(consume_single_use_locked(&p));
 assert(committed&&!strcmp(stored_key,"u00001234")&&!app.settings.core.policy.credentials[0].enabled);
 // The revision is kept (other accesses' in-flight actions stay valid); the counter moves.
 assert(app.settings.revision==41&&p.policy_revision==41&&app.consumed==1&&!edits.busy);
 // Edit in progress, NVS write or commit failure: denied, nothing changes.
 fixture(true);edits.busy=true;p=plan();assert(!consume_single_use_locked(&p)&&!stored&&app.settings.core.policy.credentials[0].enabled&&app.consumed==0);
 fixture(true);fail_set=true;p=plan();assert(!consume_single_use_locked(&p)&&app.settings.core.policy.credentials[0].enabled&&app.consumed==0&&!edits.busy);
 fixture(true);fail_commit=true;p=plan();assert(!consume_single_use_locked(&p)&&app.settings.core.policy.credentials[0].enabled&&p.policy_revision==41&&!edits.busy);
 fixture(true);app.used=0;p=plan();assert(!consume_single_use_locked(&p)&&app.settings.core.policy.credentials[0].enabled);
 puts("PASS extracted single-use consumption: write-ahead marker, revision kept, consumed counter, fail-closed on lock/NVS errors");
 return 0;
}
'''


def main() -> None:
    source = SOURCE.read_text()
    key = extract_function(source, "static void used_key(uint32_t credential_id, char key[10])")
    consume = extract_function(source, "static bool consume_single_use_locked(skac_action_plan_t *plan)")
    program = PRELUDE + key + "\n" + consume + "\n" + TESTS
    with tempfile.TemporaryDirectory(prefix="skac-single-use-") as tmp:
        c_path = Path(tmp) / "test_single_use.c"
        binary = Path(tmp) / "test_single_use"
        c_path.write_text(program)
        command = ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined"]
        for include in ["components/access_manager/include", "components/skac_config/include",
                        "components/skac_access/include", "components/skac_hardware/include"]:
            command += ["-I", str(ROOT / include)]
        cache = (BUILD / "CMakeCache.txt").read_text()
        import re
        json_source = re.search(r"^SKAC_JSON_SOURCE:[^=]*=(.+)$", cache, re.MULTILINE).group(1)
        command += ["-I", str(Path(json_source) / "cJSON"), str(c_path), "-o", str(binary)]
        subprocess.run(command, check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
