#!/bin/bash
# 探查用户指定的两个 4.19 内核仓库
set -u
for R in dandelion-4.19-purity blossom-4.19-universal; do
  echo "=============================================================="
  echo "== $R"
  echo "=============================================================="
  curl -s "https://api.github.com/repos/plmzaq2112/$R" > /tmp/repo.json
  python3 - <<'PY'
import json
d = json.load(open("/tmp/repo.json"))
if "message" in d:
    print("  ERROR:", d["message"])
else:
    for k in ("description", "default_branch", "size", "pushed_at", "fork", "stargazers_count", "language"):
        print("  %-16s %s" % (k, d.get(k)))
PY
  echo "  --- branches ---"
  curl -s "https://api.github.com/repos/plmzaq2112/$R/branches?per_page=100" > /tmp/br.json
  python3 - <<'PY'
import json
try:
    d = json.load(open("/tmp/br.json"))
    if isinstance(d, dict):
        print("   ", d.get("message"))
    else:
        for b in d:
            print("    %-40s %s" % (b["name"], b["commit"]["sha"][:12]))
except Exception as e:
    print("   parse error", e)
PY
  echo "  --- tags/releases ---"
  curl -s "https://api.github.com/repos/plmzaq2112/$R/tags?per_page=20" > /tmp/tg.json
  python3 - <<'PY'
import json
try:
    d = json.load(open("/tmp/tg.json"))
    if isinstance(d, dict):
        print("   ", d.get("message"))
    elif not d:
        print("    (no tags)")
    else:
        for t in d[:20]:
            print("    ", t["name"])
except Exception as e:
    print("   parse error", e)
PY
  echo
done
