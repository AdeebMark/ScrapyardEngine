# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Drop entries from src/gen/spu_jobs.c whose job_<FP> lift is missing from
src/spu_gen, so the build links while only some jobs are lifted.
Run from the repo root. Idempotent; `git checkout src/gen/spu_jobs.c` restores."""
import os, re
p = "src/gen/spu_jobs.c"
have = {d[4:] for d in os.listdir("src/spu_gen") if d.startswith("job_")}
out, skip = [], set()
for ln in open(p, encoding="utf-8").read().split("\n"):
    m = re.search(r"job_([0-9A-F]{16})_spu", ln)
    if m and m.group(1) not in have:
        skip.add(m.group(1)); continue
    out.append(ln)
open(p, "w", encoding="utf-8", newline="\n").write("\n".join(out))
print("kept", len(have), "dropped", sorted(skip))
