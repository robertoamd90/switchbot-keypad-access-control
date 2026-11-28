#!/usr/bin/env python3
"""Compile the exact production history formatter against synthetic UTF-8 names."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "components/access_manager/access_manager.c"
BUILD = ROOT / "build/host"


def extract_function(source: str, signature: str) -> str:
    start = source.find(signature)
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
#include <string.h>
#include "access_settings.h"
#include "skac_access.h"
#include "skac_config.h"
static struct { access_settings_t settings; } app;
static void history_action_append(char *out,size_t capacity,size_t *used,const skac_action_t *action);
static size_t longest_valid_prefix(const char *text,size_t limit){
 size_t expected=0,total=strlen(text);if(limit>total)limit=total;char candidate[160];assert(limit<sizeof(candidate));
 for(size_t n=1;n<=limit;n++){memcpy(candidate,text,n);candidate[n]=0;if(skac_label_valid(candidate,n+1))expected=n;}
 return expected;
}
static void check_one(const char *name,size_t capacity){
 assert(skac_label_valid(name,ACCESS_LABEL_SIZE));
 const size_t label_size=longest_valid_prefix(name,sizeof(app.settings.hardware.outputs[0].name)-1u);
 memcpy(app.settings.hardware.outputs[0].name,name,label_size);app.settings.hardware.outputs[0].name[label_size]=0;
 assert(skac_label_valid(app.settings.hardware.outputs[0].name,sizeof(app.settings.hardware.outputs[0].name)));
 skac_action_t action={.id=1,.kind=SKAC_ACTION_SET_ACTIVE,.output_index=0};
 char full[128];snprintf(full,sizeof(full),"%s [set active]",app.settings.hardware.outputs[0].name);
 char output[96];size_t used=0;memset(output,0xa5,sizeof(output));
 history_action_append(output,capacity,&used,&action);
 size_t expected=longest_valid_prefix(full,capacity-1);
 assert(used==expected&&strlen(output)==expected&&memcmp(output,full,expected)==0&&output[used]==0);
 assert(!used||skac_label_valid(output,capacity));
}
static void test_multi_action_utf8(void){
 const char *first="Gate";
 const char *second="Étage🔐門禁訪客访问";
 app.settings.hardware.output_count=2;
 assert(strlen(first)<sizeof(app.settings.hardware.outputs[0].name));
 assert(strlen(second)<sizeof(app.settings.hardware.outputs[1].name));
 strcpy(app.settings.hardware.outputs[0].name,first);strcpy(app.settings.hardware.outputs[1].name,second);
 skac_action_t a={.id=1,.kind=SKAC_ACTION_SET_ACTIVE,.output_index=0};
 skac_action_t b={.id=2,.kind=SKAC_ACTION_SET_ACTIVE,.output_index=1};
 char full[160];snprintf(full,sizeof(full),"%s [set active], %s [set active]",first,second);
 for(size_t capacity=1;capacity<=96;capacity++){
  char output[96];size_t used=0;memset(output,0xa5,sizeof(output));
  history_action_append(output,capacity,&used,&a);history_action_append(output,capacity,&used,&b);
  size_t expected=longest_valid_prefix(full,capacity-1);
  assert(used==expected&&strlen(output)==expected&&memcmp(output,full,expected)==0&&output[used]==0);
  assert(!used||skac_label_valid(output,capacity));
 }
}
'''

TESTS = r'''
int main(void){
 static const char *names[]={
  "Accès entrée principale bâtiment nord Étage",
  "🔐 Porte d'entrée 🚪 badge invité",
  "门禁系统入口訪客通行控制",
  "Accès🔐門禁🚪訪客入口中文",
  "Étage二🔑訪客🗝️控制门口"
 };
 memset(&app.settings,0,sizeof(app.settings));
 app.settings.hardware.output_count=1;
 for(size_t i=0;i<sizeof(names)/sizeof(names[0]);i++){
  size_t n=strlen(names[i]);assert(n<ACCESS_LABEL_SIZE&&skac_label_valid(names[i],ACCESS_LABEL_SIZE));
  for(size_t capacity=1;capacity<=96;capacity++)check_one(names[i],capacity);
 }
 test_multi_action_utf8();
 puts("PASS extracted history action summary: UTF-8 accent/emoji/CJK boundaries across capacities 1..96 and multiple actions");
 return 0;
}
'''


def main() -> None:
    source = SOURCE.read_text()
    signature = "static void history_action_append(char *out, size_t capacity, size_t *used,"
    function = extract_function(source, signature)
    for token in ("snprintf", "skac_label_valid", "*used >= capacity"):
        if token not in function:
            raise AssertionError(f"production history formatter lost expected bound/validation: {token}")
    cache = (BUILD / "CMakeCache.txt").read_text()
    match = re.search(r"^SKAC_JSON_SOURCE:[^=]*=(.+)$", cache, re.MULTILINE)
    if not match:
        raise AssertionError("host build cache lacks the pinned cJSON source path")
    json_include = Path(match.group(1)) / "cJSON"
    program = PRELUDE + "\n" + function + "\n" + TESTS
    with tempfile.TemporaryDirectory(prefix="skac-history-summary-") as tmp:
        c_path = Path(tmp) / "test_history_summary.c"
        binary = Path(tmp) / "test_history_summary"
        c_path.write_text(program)
        command = ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined"]
        for include in (
            ROOT / "components/access_manager/include",
            ROOT / "components/skac_access/include",
            ROOT / "components/skac_config/include",
            json_include,
        ):
            command += ["-I", str(include)]
        command += [str(c_path), str(BUILD / "libskac_config.a"), "-o", str(binary)]
        subprocess.run(command, check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
