#!/usr/bin/env python3
# logsum.py — สรุป NDJSON log ต่อวัน (เทียบกับเวอร์ชัน Blood)
import sys, json
from collections import defaultdict

def summarize(text):
    days = defaultdict(lambda: {"hits": 0, "ok": 0, "err": 0, "latency_total": 0})
    for line in text.splitlines():
        if not line:
            continue
        e = json.loads(line)
        d = days[e["ts"][:10]]
        d["hits"] += 1
        d["latency_total"] += e.get("latency_ms", 0)
        if e.get("status") == "ok":
            d["ok"] += 1
        else:
            d["err"] += 1
    return days

def main():
    text = open(sys.argv[1]).read()
    days = summarize(text)
    print("date        hits   ok   err   avg_ms")
    for date in sorted(days):
        d = days[date]
        avg = d["latency_total"] // d["hits"] if d["hits"] else 0
        print(f"{date}   {d['hits']}   {d['ok']}   {d['err']}   {avg}")

if __name__ == "__main__":
    main()
