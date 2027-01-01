// One file out of a .zip, by its exact name: the report in a run's artifact
// (src/apps-github.js). The archive is someone else's bytes: every offset is
// checked against its length, the file is refused when it says it is larger
// than `most`, and the inflating stops at `most` whatever it says.
const u16 = (b, o) => b[o] | (b[o + 1] << 8);
const u32 = (b, o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;

export async function unzipFile(zip, name, most) {
  // The end record: in the last 64 KB, the last one found
  let end = -1;
  for (let i = zip.length - 22; i >= Math.max(0, zip.length - 65557); i--) if (u32(zip, i) === 0x06054b50) { end = i; break; }
  if (end < 0) return null;
  const count = u16(zip, end + 10), size = u32(zip, end + 12);
  let at = u32(zip, end + 16);
  if (at + size > end) return null;
  const want = new TextEncoder().encode(name);
  for (let n = 0; n < count && at + 46 <= end; n++) {
    if (u32(zip, at) !== 0x02014b50) return null;
    const method = u16(zip, at + 10), packed = u32(zip, at + 20), full = u32(zip, at + 24);
    const nameLen = u16(zip, at + 28), local = u32(zip, at + 42);
    const here = zip.subarray(at + 46, at + 46 + nameLen);
    at += 46 + nameLen + u16(zip, at + 30) + u16(zip, at + 32);
    if (here.length !== want.length || !here.every((c, i) => c === want[i])) continue;
    if (full > most || local + 30 > zip.length || u32(zip, local) !== 0x04034b50) return null;
    const from = local + 30 + u16(zip, local + 26) + u16(zip, local + 28);
    if (from + packed > zip.length) return null;
    const data = zip.subarray(from, from + packed);
    if (method === 0) return data.length <= most ? data : null;
    if (method !== 8) return null;
    return inflate(data, most);
  }
  return null;
}

async function inflate(data, most) {
  const reader = new Response(data).body.pipeThrough(new DecompressionStream("deflate-raw")).getReader();
  const parts = [];
  let got = 0;
  try {
    for (;;) {
      const { done, value } = await reader.read();
      if (done) break;
      got += value.length;
      if (got > most) { await reader.cancel(); return null; }
      parts.push(value);
    }
  } catch { return null; }
  const out = new Uint8Array(got);
  let o = 0;
  for (const p of parts) { out.set(p, o); o += p.length; }
  return out;
}
