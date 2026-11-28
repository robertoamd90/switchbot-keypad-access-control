#!/usr/bin/env python3
"""Exercise the actual native history budget function with synthetic NVS state."""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "components/access_history/access_history_native.c"
text = SOURCE.read_text()
start = text.index("static bool storage_budget(unsigned retention)")
body = text.index("{", start)
depth = 1
end = body + 1
while depth:
    depth += (text[end] == "{") - (text[end] == "}")
    end += 1
function = text[start:end]

prefix = r'''
#include "skac_config.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define ESP_OK 0
#define ESP_ERR_NVS_NOT_FOUND 1
#define NVS_READONLY 0
#define ACCESS_HISTORY_MAX 128u
typedef int esp_err_t;
typedef int nvs_handle_t;
typedef struct {size_t free_entries;} nvs_stats_t;
static struct {uint64_t slots[128];} history;
static uint8_t manifest[20];
static size_t manifest_size,legacy_size,free_entries;
static int open_error,manifest_error,legacy_error,stats_error;
static esp_err_t nvs_get_stats(const char *partition,nvs_stats_t *out)
{assert(!strcmp(partition,"config"));out->free_entries=free_entries;return stats_error;}
static esp_err_t nvs_open_from_partition(const char *partition,const char *ns,int mode,nvs_handle_t *out)
{assert(!strcmp(partition,"config")&&!strcmp(ns,"access")&&mode==NVS_READONLY);*out=1;return open_error;}
static void nvs_close(nvs_handle_t handle){assert(handle==1);}
static esp_err_t nvs_get_blob(nvs_handle_t handle,const char *key,void *out,size_t *size)
{
 assert(handle==1);
 if(!strcmp(key,"manifest")){
  if(manifest_error)return manifest_error;
  if(*size<manifest_size)return 9;
  if(out){memcpy(out,manifest,manifest_size);}
  *size=manifest_size;
  return ESP_OK;
 }
 assert(!strcmp(key,"state")&&!out);*size=legacy_size;return legacy_error;
}
static void put32(uint8_t *p,uint32_t value)
{for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(value>>(i*8));}
static void setup(uint32_t profile)
{
 memset(&history,0,sizeof(history));memset(manifest,0,sizeof(manifest));
 memcpy(manifest,"SKAM",4);manifest[4]=1;manifest[5]='a';manifest[6]=(uint8_t)((profile+2047u)/2048u);
 put32(manifest+8,profile);put32(manifest+12,1);put32(manifest+16,skac_crc32(manifest,16));
 manifest_size=20;legacy_size=0;free_entries=1600;open_error=manifest_error=stats_error=0;
 legacy_error=ESP_ERR_NVS_NOT_FOUND;
}
'''
suffix = r'''
int main(void)
{
 setup(10000);
 assert(storage_budget(32));assert(!storage_budget(64));assert(!storage_budget(128));
 // Missing old JSON must not make an existing banked profile look empty.
 setup(1000);assert(storage_budget(128));
 setup(10000);
 for(size_t i=0;i<sizeof(manifest);i++){manifest[i]^=1;assert(!storage_budget(32));manifest[i]^=1;}
 for(size_t n=0;n<20;n++){manifest_size=n;assert(!storage_budget(32));}
 setup(10000);manifest_error=ESP_ERR_NVS_NOT_FOUND;legacy_error=ESP_OK;legacy_size=10000;
 assert(storage_budget(32));assert(!storage_budget(64));
 setup(10000);manifest_error=7;assert(!storage_budget(32));
 setup(10000);open_error=7;assert(!storage_budget(32));
 setup(10000);stats_error=7;assert(!storage_budget(32));
 setup(10000);manifest_error=ESP_ERR_NVS_NOT_FOUND;legacy_error=7;assert(!storage_budget(32));
 setup(10000);for(size_t i=0;i<128;i++)history.slots[i]=i+1;assert(storage_budget(32));
 puts("PASS history NVS budget: banked/legacy profiles, replacement headroom, corruption and storage errors");
 return 0;
}
'''
with tempfile.TemporaryDirectory(prefix="skac-history-budget-") as directory:
    source = Path(directory) / "budget.c"
    executable = Path(directory) / "budget"
    source.write_text(prefix + function + suffix)
    subprocess.run(
        [os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
         "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
         "-I" + str(ROOT / "components/skac_config/include"), str(source),
         str(ROOT / "components/skac_config/skac_config.c"), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
