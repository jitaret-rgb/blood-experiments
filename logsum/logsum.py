#!/usr/bin/env python3
# logsum.py — สรุป NDJSON log (reference ฝั่ง Python สำหรับ differential test เทียบกับ main.blood)
import sys, json
from collections import defaultdict

def summarize(text, key_fn):
    groups = defaultdict(lambda: {"hits": 0, "ok": 0, "err": 0, "latency_total": 0})
    for line in text.splitlines():
        if not line:
            continue
        e = json.loads(line)
        g = groups[key_fn(e)]
        g["hits"] += 1
        g["latency_total"] += e.get("latency_ms", 0)
        if e.get("status") == "ok":
            g["ok"] += 1
        else:
            g["err"] += 1
    return groups

def print_table(title, groups):
    print(title)
    print("key        hits   ok   err   avg_ms")
    for key in sorted(groups):
        g = groups[key]
        avg = g["latency_total"] // g["hits"] if g["hits"] else 0
        print(f"{key}   {g['hits']}   {g['ok']}   {g['err']}   {avg}")

def main():
    text = open(sys.argv[1]).read()
    print_table("per date:", summarize(text, lambda e: e["ts"][:10]))
    print()
    print_table("per blog:", summarize(text, lambda e: e.get("blog", "unknown")))

if __name__ == "__main__":
    main()
