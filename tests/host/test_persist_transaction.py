#!/usr/bin/env python3
"""Run the production access-bank transaction against an in-memory typed NVS model."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "components/access_manager/access_manager.c"
BUILD = ROOT / "build/host"


def extract_function(source: str, signature: str) -> str:
    start = source.rfind(signature)
    if start < 0:
        raise AssertionError(f"production function signature missing: {signature}")
    opening = source.find("{", start)
    if opening < 0:
        raise AssertionError(f"body missing for {signature}")
    depth = 0
    quote = None
    escaped = line_comment = block_comment = False
    index = opening
    while index < len(source):
        ch = source[index]
        next_ch = source[index + 1] if index + 1 < len(source) else ""
        if line_comment:
            if ch == "\n":
                line_comment = False
        elif block_comment:
            if ch == "*" and next_ch == "/":
                block_comment = False
                index += 1
        elif quote:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == quote:
                quote = None
        elif ch == "/" and next_ch == "/":
            line_comment = True
            index += 1
        elif ch == "/" and next_ch == "*":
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
#include <stdlib.h>
#include <string.h>
#include "access_persist.h"
#include "access_snapshot.h"
#include "access_settings.h"
#include "skac_config.h"
#define ESP_OK 0
#define ESP_FAIL (-1)
#define ESP_ERR_NO_MEM (-2)
#define ESP_ERR_INVALID_STATE (-3)
#define ESP_ERR_INVALID_SIZE (-4)
#define ESP_ERR_INVALID_CRC (-5)
#define ESP_ERR_NVS_NOT_FOUND (-6)
#define ESP_ERR_NVS_NOT_ENOUGH_SPACE (-7)
#define NVS_READWRITE 1
#define ACCESS_PERSIST_CHUNK_SIZE 2048u
#define ACCESS_PERSIST_MAX_CHUNKS ((ACCESS_PERSIST_MAX + ACCESS_PERSIST_CHUNK_SIZE - 1u) / ACCESS_PERSIST_CHUNK_SIZE)
typedef int esp_err_t;
typedef struct fake_nvs *nvs_handle_t;
typedef struct { size_t free_entries; } nvs_stats_t;
typedef struct { char key[16]; size_t size; uint8_t data[ACCESS_PERSIST_CHUNK_SIZE+64]; bool present; } entry_t;
typedef struct fake_nvs { entry_t durable[64], pending[64]; bool pending_used; } fake_nvs_t;
typedef struct { char op, key[16]; unsigned commit; } log_entry_t;
static fake_nvs_t store;
static log_entry_t operations[1024];static size_t operation_count;
static char fail_set_key[8], corrupt_read_key[8];static bool corruption_used;
static unsigned fail_commit_number, commit_number;static bool apply_failed_commit;
static struct { uint32_t storage_bytes; nvs_handle_t used; bool storage_legacy; } app;
static esp_err_t nvs_erase_all(nvs_handle_t nvs){(void)nvs;return ESP_OK;} // consumption markers: not modeled
typedef struct { nvs_handle_t nvs; char bank; uint8_t *chunk; size_t used,index,total; } access_persist_writer_t;
typedef struct { char bank; uint8_t count; uint32_t size,generation; } access_persist_manifest_t;
typedef struct { nvs_handle_t nvs; char bank; size_t size,position,chunk_position,chunk_length; unsigned chunk_index; uint8_t *chunk; } access_persist_reader_t;
static void log_op(char op,const char *key,unsigned commit){assert(operation_count<1024);log_entry_t *e=&operations[operation_count++];e->op=op;e->commit=commit;if(key)snprintf(e->key,sizeof(e->key),"%s",key);}
static entry_t *find(entry_t *table,const char *key){for(size_t i=0;i<64;i++)if(table[i].present&&!strcmp(table[i].key,key))return &table[i];return NULL;}
static entry_t *get_slot(entry_t *table,const char *key){entry_t *e=find(table,key);if(e)return e;for(size_t i=0;i<64;i++)if(!table[i].present){e=&table[i];memset(e,0,sizeof(*e));e->present=true;snprintf(e->key,sizeof(e->key),"%s",key);return e;}return NULL;}
static void apply_pending(void){for(size_t i=0;i<64;i++)if(store.pending[i].present){entry_t *p=&store.pending[i];if(p->size==SIZE_MAX){entry_t *d=find(store.durable,p->key);if(d)memset(d,0,sizeof(*d));}else{entry_t *d=get_slot(store.durable,p->key);assert(d);*d=*p;}}memset(store.pending,0,sizeof(store.pending));store.pending_used=false;}
static esp_err_t nvs_open_from_partition(const char *partition,const char *name,int mode,nvs_handle_t *out){assert(!strcmp(partition,"config")&&!strcmp(name,"access")&&mode==NVS_READWRITE);*out=&store;return ESP_OK;}
static void nvs_close(nvs_handle_t nvs){assert(nvs==&store);memset(store.pending,0,sizeof(store.pending));store.pending_used=false;}
static esp_err_t nvs_get_blob(nvs_handle_t nvs,const char *key,void *out,size_t *size){assert(nvs==&store&&size);entry_t *e=find(store.pending,key);if(e&&e->size==SIZE_MAX)return ESP_ERR_NVS_NOT_FOUND;if(!e)e=find(store.durable,key);if(!e)return ESP_ERR_NVS_NOT_FOUND;if(!out){*size=e->size;return ESP_OK;}if(*size<e->size){*size=e->size;return ESP_ERR_INVALID_SIZE;}memcpy(out,e->data,e->size);*size=e->size;if(!strcmp(key,corrupt_read_key)&&!corruption_used&&e->size){((uint8_t *)out)[0]^=1;corruption_used=true;}return ESP_OK;}
static esp_err_t nvs_set_blob(nvs_handle_t nvs,const char *key,const void *data,size_t size){assert(nvs==&store&&size<=sizeof(store.pending[0].data));log_op('S',key,0);if(fail_set_key[0]&&!strcmp(key,fail_set_key)){fail_set_key[0]=0;return ESP_FAIL;}entry_t *e=get_slot(store.pending,key);if(!e)return ESP_FAIL;e->size=size;memcpy(e->data,data,size);store.pending_used=true;return ESP_OK;}
static esp_err_t nvs_erase_key(nvs_handle_t nvs,const char *key){assert(nvs==&store);log_op('E',key,0);if(!find(store.pending,key)&&!find(store.durable,key))return ESP_ERR_NVS_NOT_FOUND;entry_t *e=get_slot(store.pending,key);if(!e)return ESP_FAIL;e->size=SIZE_MAX;store.pending_used=true;return ESP_OK;}
static esp_err_t nvs_commit(nvs_handle_t nvs){assert(nvs==&store);++commit_number;log_op('C',NULL,commit_number);if(commit_number==fail_commit_number){if(apply_failed_commit)apply_pending();else{memset(store.pending,0,sizeof(store.pending));store.pending_used=false;}return ESP_FAIL;}apply_pending();return ESP_OK;}
static esp_err_t nvs_get_stats(const char *partition,nvs_stats_t *stats){assert(!strcmp(partition,"config"));stats->free_entries=1000000;return ESP_OK;}
static void seed(const char *key,const void *data,size_t size){entry_t *e=get_slot(store.durable,key);assert(e&&size<=sizeof(e->data));e->size=size;memcpy(e->data,data,size);}
static bool has_key(const char *key){return find(store.durable,key)!=NULL;}
static void seed_old_manifest(void){
 access_settings_t old;access_settings_init(&old,SKAC_TARGET_ESP32C3);uint8_t encoded[ACCESS_PERSIST_MAX];size_t size=0;
 assert(access_persist_encode(&old,encoded,sizeof(encoded),&size));assert(size>0&&size<=ACCESS_PERSIST_CHUNK_SIZE);
 seed("a00",encoded,size);uint8_t manifest[20]={'S','K','A','M',1,'a',1,0};
 manifest[8]=(uint8_t)size;manifest[9]=(uint8_t)(size>>8);manifest[10]=(uint8_t)(size>>16);manifest[11]=(uint8_t)(size>>24);manifest[12]=1;
 uint32_t crc=skac_crc32(manifest,16);for(unsigned i=0;i<4;i++)manifest[16+i]=(uint8_t)(crc>>(8*i));seed("manifest",manifest,sizeof(manifest));
 const uint8_t legacy[]={1,2,3};seed("state",legacy,sizeof(legacy));
}
static void reset_store(void){memset(&store,0,sizeof(store));memset(operations,0,sizeof(operations));operation_count=commit_number=0;fail_set_key[0]=corrupt_read_key[0]=0;corruption_used=false;fail_commit_number=0;apply_failed_commit=false;app.storage_bytes=0;app.storage_legacy=false;seed_old_manifest();}
static access_settings_t candidate(void){access_settings_t s;access_settings_init(&s,SKAC_TARGET_ESP32C3);s.revision=2;s.board.configured=true;strcpy(s.board.name,"Synthetic settings");s.board.gpio=UINT64_C(1)<<3;return s;}
static void assert_manifest_old(void){entry_t *m=find(store.durable,"manifest");assert(m&&m->size==20&&m->data[5]=='a'&&m->data[12]==1);entry_t *a=find(store.durable,"a00");assert(a&&a->size>0);assert(has_key("state"));}
static void assert_active_never_erased(void){for(size_t i=0;i<operation_count;i++)assert(!(operations[i].op=='E'&&operations[i].key[0]=='a'&&operations[i].key[1]>='0'&&operations[i].key[1]<='9'));}
static size_t event_index(char op,const char *key,unsigned commit){for(size_t i=0;i<operation_count;i++)if(operations[i].op==op&&(!key||!strcmp(operations[i].key,key))&&(!commit||operations[i].commit==commit))return i;return SIZE_MAX;}
'''

TESTS = r'''
static bool compact_mode;
static esp_err_t save(access_settings_t *settings){
 uint8_t chunk[ACCESS_PERSIST_CHUNK_SIZE];
 if(!compact_mode)return persist_profile(settings,NULL,chunk);
 access_snapshot_t image={0};assert(access_snapshot_capture(&image,settings));
 const esp_err_t result=persist_profile(NULL,&image,chunk);access_snapshot_free(&image);return result;
}
static void test_chunk_failure(void){reset_store();snprintf(fail_set_key,sizeof(fail_set_key),"b00");access_settings_t next=candidate();assert(save(&next)==ESP_FAIL);assert_manifest_old();assert_active_never_erased();assert(event_index('C',NULL,3)==SIZE_MAX);}
static void test_staging_commit_failure(void){reset_store();fail_commit_number=2;access_settings_t next=candidate();assert(save(&next)==ESP_FAIL);assert_manifest_old();assert_active_never_erased();assert(event_index('C',NULL,3)==SIZE_MAX);}
static void test_staged_decode_corruption(void){reset_store();snprintf(corrupt_read_key,sizeof(corrupt_read_key),"b00");access_settings_t next=candidate();assert(save(&next)==ESP_ERR_INVALID_CRC);assert(corruption_used);assert_manifest_old();assert_active_never_erased();assert(event_index('S',"manifest",0)==SIZE_MAX);}
static void test_ambiguous_manifest_commit(void){
 reset_store();fail_commit_number=3;apply_failed_commit=true;access_settings_t next=candidate();assert(save(&next)==ESP_OK);
 entry_t *m=find(store.durable,"manifest");assert(m&&m->data[5]=='b'&&m->data[12]==2);assert(!has_key("state"));assert_active_never_erased();
 const size_t durable_commit=event_index('C',NULL,3),legacy_erase=event_index('E',"state",0);assert(durable_commit<legacy_erase);
}
static void test_lost_manifest_commit(void){reset_store();fail_commit_number=3;apply_failed_commit=false;access_settings_t next=candidate();assert(save(&next)==ESP_FAIL);assert_manifest_old();assert_active_never_erased();assert(event_index('E',"state",0)==SIZE_MAX);}
static void test_normal_commit_cleanup(void){reset_store();access_settings_t next=candidate();assert(save(&next)==ESP_OK);entry_t *m=find(store.durable,"manifest");assert(m&&m->data[5]=='b'&&m->data[12]==2);assert(!has_key("state"));assert_active_never_erased();const size_t durable_commit=event_index('C',NULL,3),legacy_erase=event_index('E',"state",0);assert(durable_commit<legacy_erase);}
int main(void){for(unsigned mode=0;mode<2;mode++){compact_mode=mode!=0;test_chunk_failure();test_staging_commit_failure();test_staged_decode_corruption();test_ambiguous_manifest_commit();test_lost_manifest_commit();test_normal_commit_cleanup();}puts("PASS exact production access-bank transaction: candidate/compact staging, readback, ambiguous manifest commit, active bank and cleanup ordering");return 0;}
'''


def main() -> None:
    source = SOURCE.read_text()
    signatures = [
        "static bool access_persist_count(void *context, const uint8_t *data, size_t size)",
        "static bool access_manifest_read(nvs_handle_t nvs, access_persist_manifest_t *manifest,",
        "static bool access_persist_read_chunk(void *context, uint8_t *out, size_t size)",
        "static bool access_persist_write_chunk(void *context, const uint8_t *data, size_t size)",
        "static bool access_persist_compare_chunk(void *context, const uint8_t *data, size_t size)",
        "static esp_err_t persist_profile(const access_settings_t *settings, const access_snapshot_t *snapshot,",
    ]
    functions = [extract_function(source, signature) for signature in signatures]
    persist_body = functions[-1]
    for token in ("access_persist_compare_chunk", "nvs_set_blob", "nvs_commit", "access_manifest_read", "nvs_erase_key"):
        if token not in persist_body:
            raise AssertionError(f"production bank transaction lost expected stage: {token}")
    if persist_body.index("access_persist_compare_chunk") > persist_body.index("nvs_set_blob(nvs, \"manifest\""):
        raise AssertionError("staged bytes must be verified before publishing the new manifest")
    if persist_body.index("nvs_set_blob(nvs, \"manifest\"") > persist_body.index('nvs_erase_key(nvs, "state")'):
        raise AssertionError("legacy cleanup must follow manifest publication")

    program = PRELUDE + "\n" + "\n".join(functions) + "\n" + TESTS
    compile_and_run(program)


def compile_and_run(program: str, extra_sources: tuple[str, ...] = ()) -> None:
    with tempfile.TemporaryDirectory(prefix="skac-access-transaction-") as tmp:
        c_path = Path(tmp) / "test_persist_transaction.c"
        binary = Path(tmp) / "test_persist_transaction"
        c_path.write_text(program)
        command = ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined"]
        command += ["-I", str(ROOT / "components/access_manager/include")]
        command += ["-I", str(ROOT / "components/skac_access/include")]
        command += ["-I", str(ROOT / "components/skac_config/include")]
        command += ["-I", str(ROOT / "components/skac_access/private_include")]
        command += ["-I", str(ROOT / "components/access_manager")]
        command += ["-I", str(ROOT / "components/skac_config")]
        command += ["-I", str(ROOT / "components/skac_access")]
        command += ["-I", str(ROOT / "components/skac_store/include")]
        command += ["-I", str(ROOT / "components/skac_hardware/include")]
        command += ["-I", str(ROOT / "components/skac_executor/include")]
        command += ["-I", str(BUILD / "external-crypto")]
        command += ["-I", str(BUILD / "external-crypto/include")]
        # cJSON is only an include dependency through access_settings.h.
        import re
        cache = (BUILD / "CMakeCache.txt").read_text()
        match = re.search(r"^SKAC_JSON_SOURCE:[^=]*=(.+)$", cache, re.MULTILINE)
        if not match:
            raise AssertionError("host build cache lacks the pinned cJSON path")
        command += ["-I", str(Path(match.group(1)) / "cJSON")]
        command += [
            str(c_path),
            *extra_sources,
            str(BUILD / "libaccess_settings.a"),
            str(BUILD / "libskac_access.a"),
            str(BUILD / "libskac_config.a"),
            str(BUILD / "libskac_json.a"),
            "-lm", "-o", str(binary),
        ]
        subprocess.run(command, check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
