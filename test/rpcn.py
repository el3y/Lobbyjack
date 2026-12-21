#!/usr/bin/env python3
# Tests the RPCN page parser (source/rpcn.c) against a small saved page.
import json, os, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
passed = failed = 0

def check(label, cond, extra=""):
    global passed, failed
    if cond:
        passed += 1
    else:
        failed += 1
        print(f"FAIL: {label} {extra}")

with tempfile.TemporaryDirectory() as t:
    main = os.path.join(t, "main.c")
    open(main, "w").write(
        '#include <stdio.h>\n#include <stdlib.h>\n#include "rpcn.h"\n'
        'int lp_fetch(const char*u,const char*h,char*o,size_t s){(void)u;(void)h;(void)o;(void)s;return 0;}\n'
        'void dbg(const char*f,...){(void)f;}\n'
        'int main(int c,char**v){(void)c;FILE*fp=fopen(v[1],"rb");fseek(fp,0,SEEK_END);long n=ftell(fp);'
        'fseek(fp,0,SEEK_SET);char*b=malloc(n+1);size_t r=fread(b,1,n,fp);b[r]=0;fclose(fp);'
        'static char out[8192];rpcn_parse(b,out,sizeof out);printf("%s",out);return 0;}\n')
    exe = os.path.join(t, "rpcntest")
    cc = subprocess.run(["gcc", "-Wall", "-Wextra", "-Werror",
                         f"-I{ROOT}/include", "-o", exe, main, f"{ROOT}/source/rpcn.c"],
                        capture_output=True, text=True)
    check("parser compiles cleanly", cc.returncode == 0, cc.stderr)
    if cc.returncode == 0:
        out = subprocess.run([exe, f"{HERE}/rpcn-fixture.html"], capture_output=True, text=True).stdout
        j = json.loads(out)
        check("total players parsed", j["total"] == 42, j["total"])
        names = [g["name"] for g in j["games"]]
        check("preview link with no count is skipped", "Preview Game" not in names, names)
        check("two real games listed", len(j["games"]) == 2, names)
        check("apostrophe entity decoded", "Demon's Souls" in names, names)
        check("ampersand entity decoded", "Tom & Jerry" in names, names)
        by = {g["name"]: g["online"] for g in j["games"]}
        check("online counts correct", by.get("Demon's Souls") == 13 and by.get("Tom & Jerry") == 2, by)

print(f"{passed} passed, {failed} failed")
sys.exit(1 if failed else 0)
