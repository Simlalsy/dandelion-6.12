#!/bin/bash
# 抓取用户仓库的官方 release 内核，用来做"打包链路 vs 我们自编内核"的最终对照
set -u
OUT=/mnt/e/dandelion-6.12/out
W=/root/src/rel
mkdir -p "$W"
cd "$W" || exit 1

echo "=== 查询最新 release ==="
curl -s "https://api.github.com/repos/plmzaq2112/blossom-4.19-universal/releases/latest" -o rel.json
python3 - <<'PY'
import json
d = json.load(open("/root/src/rel/rel.json"))
if "message" in d:
    print("  ERROR:", d["message"]); raise SystemExit
print("  tag     :", d.get("tag_name"))
print("  name    :", d.get("name"))
print("  published:", d.get("published_at"))
for a in d.get("assets", []):
    print("  asset   : %-50s %8d bytes" % (a["name"], a["size"]))
    print("            %s" % a["browser_download_url"])
PY
