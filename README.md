# blood-experiments

ทดลองใช้ภาษา [Blood](https://github.com/anomalyco/blood) (ภาษา systems programming ใหม่จากทีม Anomaly/OpenCode —
memory-safe โดยไม่มี lifetime annotation, refinement types, typed effects, property testing ในตัว compiler)

> สถานะภาษา: **pre-alpha (0.x)** — ไม่มี backward compatibility ก่อน 1.0, crypto/TLS ใน std ยังไม่ผ่าน audit
> โปรเจกต์นี้เป็น **sandbox experiment เท่านั้น** อย่าเอา pattern ไปใช้กับ production path

## ผลการทดลอง (2026-12-28, VPS AlmaLinux 9 / Xeon E5-2695 v2)

### logsum — สรุป NDJSON log ต่อวัน (hits / ok / err / avg latency)

| รายการ | ผลลัพธ์ |
|---|---|
| Property test (additivity) | ผ่าน — `summarize(a+b) == merge(summarize(a), summarize(b))` + assertion ค่า absolute |
| Differential test เทียบ Python | ตรงกันทุกตัวเลข (ไฟล์จริง 8 บรรทัด + synthetic 100k บรรทัด) |
| Benchmark 100k บรรทัด (10.6MB) | **Blood 1.2–1.5s vs Python 1.9–2.5s (~1.7×)** (สรุป 2 ตาราง: ต่อวัน + ตาม blog) |
| Binary | `logsum` ELF x86-64, build ด้วย `BLOOD_CPU=generic` → รัน native บน Ivy Bridge ได้เลย |

### บทเรียนที่เจอจริง

1. **Differential testing จับบั๊กที่ property test จับไม่ได้** — parse ฟิลด์สุดท้ายที่ไม่มี comma
   (`"latency_ms": 455}`) ทำให้ตัวเลขติด `}` parse ไม่ผ่าน → ค่าหายเงียบ ๆ
   property test รอดเพราะเทียบ "แยก vs รวม" ของกันเอง ต้องผสม assertion ค่า absolute เสมอ
2. Compiler คุมเข้มตามคำโฆษณา: typed effects ต้องประกาศครบ (`needs`/`fails`), borrow checker
   ไม่ให้ view หนีออก scope (แต่ไม่ต้อง annotate lifetime จริง)
3. Error messages เกรด A — บอกทั้งตำแหน่ง สาเหตุ และวิธีแก้ทุกครั้ง
   (เจอจริง 8 จุด: ไม่มี `let mut`, str ไม่มี `+`, ลำดับ `needs` ก่อน `fails`, namespace, ฯลฯ)

### ข้อจำกัดบน VPS (Xeon E5 v2 = Ivy Bridge, ไม่มี AVX2)

- Blood binary ต้องการ **x86-64-v3 (AVX2)** = Intel Gen 4+ / Xeon E5 v3+ / Ryzen ทุกรุ่น
- บนเครื่องนี้ต้องรันผ่าน **Intel SDE** (จำลอง AVX2) + `BLOOD_CPU=generic` ตอน build
- ผล: `blood test` รอบละ ~24 นาที, `blood build` (release) ตันค้าง, compile กระตุก RAM เข้า swap
- **สรุป: เครื่องนี้ใช้ dev Blood ไม่ได้จริงจัง** — ต้องย้ายไปเครื่อง CPU ใหม่กว่า (แผน: laptop ที่บ้านผ่าน WireGuard)

## วิธีใช้

```bash
# build (บนเครื่องที่มี AVX2 ใช้ installer ปกติได้เลย)
curl -fsSL https://blood-lang.org/install.sh | sh

# ในโฟลเดอร์ logsum/
blood test              # รัน property test
blood build --dev -o logsum
./logsum <file.jsonl>   # สรุป log
```

ไฟล์อ้างอิงเทียบ: `logsum/logsum.py` (reference ฝั่ง Python สำหรับ differential test)

## สถานะการใช้งานจริง

- ✅ ใช้ได้ระดับ "เครื่องมือจิ้วที่ compile แล้ว": binary รัน native บนเครื่องเกือบทุกยุค (generic x86-64), เร็วกว่า Python ~2×
- ⚠️ ยังไม่ควร: สร้างระบบ/บริการใหม่ด้วย Blood (pre-alpha, API จะพัง, std crypto/TLS ไม่ผ่าน audit)
- 🔁 รอดู: หากถึง 1.0 แล้ว dev loop ดีบนเครื่องใหม่ ค่อยประเมินอีกครั้ง
