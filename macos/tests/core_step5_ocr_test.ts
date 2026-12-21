import { copyFileSync, existsSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const verify = join(import.meta.dir, "../../out/macos-dbg64/sumatra-core-verify");
const fixtureDir = join(import.meta.dir, "fixtures");
const book = join(fixtureDir, "text-book.pdf");
const settingsFixture = join(fixtureDir, "settings-windows.txt");

function must(cond: unknown, msg: string): asserts cond {
  if (!cond) throw new Error(msg);
}

async function run(env: Record<string, string>, args: string[]) {
  const proc = Bun.spawn([verify, book, ...args], {
    env: { ...process.env, ...env },
    stdout: "pipe",
    stderr: "pipe",
  });
  const [out, err] = await Promise.all([new Response(proc.stdout).text(), new Response(proc.stderr).text()]);
  const code = await proc.exited;
  return { code, out, err };
}

const modelFiles: Record<string, Uint8Array> = {
  "libonnxruntime.dylib": new Uint8Array([0x7f, 0x4f, 0x52, 0x54, 1, 2, 3]),
  "PP-OCRv6_det_tiny.onnx": new Uint8Array([8, 7, 0, 1, 2]),
  "PP-OCRv6_rec_tiny.onnx": new Uint8Array([8, 7, 0, 3, 4]),
  "ppocrv6_tiny_dict.txt": new TextEncoder().encode("a\nb\n"),
  "PP-OCRv6_det_small.onnx": new Uint8Array([8, 7, 0, 5, 6]),
  "PP-OCRv6_rec_small.onnx": new Uint8Array([8, 7, 0, 7, 8]),
  "ppocrv6_dict.txt": new TextEncoder().encode("c\nd\n"),
};
const modelHashes: Record<string, string> = {};
for (const [name, data] of Object.entries(modelFiles)) {
  modelHashes[name] = new Bun.CryptoHasher("sha256").update(data).digest("hex");
}

const server = Bun.serve({
  hostname: "127.0.0.1",
  port: 0,
  fetch(req) {
    const path = new URL(req.url).pathname.replace(/^\//, "");
    const data = modelFiles[path];
    if (!data) return new Response("not found", { status: 404 });
    return new Response(data, { status: 200, headers: { "Content-Type": "application/octet-stream" } });
  },
});

function writeManifest(path: string, base: string, tamper: boolean): void {
  const files = Object.keys(modelFiles).map((name) => ({
    name,
    url: name,
    sha256: tamper && name === "PP-OCRv6_det_tiny.onnx" ? "0".repeat(64) : modelHashes[name],
    size: modelFiles[name].length,
  }));
  writeFileSync(path, JSON.stringify({ version: 1, baseUrl: base, files }, null, 2));
}

const dir = mkdtempSync(join(tmpdir(), "sumatra-step5-ocr-"));
try {
  const settingsPath = join(dir, "settings.txt");
  copyFileSync(settingsFixture, settingsPath);
  const base = `http://127.0.0.1:${server.port}`;
  const manifest = join(dir, "manifest.json");
  writeManifest(manifest, base, false);
  const ocrDir = join(dir, "ocr");
  const env = {
    SUMATRA_SETTINGS_PATH: settingsPath,
    SUMATRA_OCR_DIR: ocrDir,
    SUMATRA_OCR_MANIFEST: manifest,
  };

  const s1 = await run(env, ["--ocr-status"]);
  must(s1.out.includes("ocr.status=0 modelsReady=0 runtimeReady=0"), `initial status: ${s1.out}`);
  must(/missingCount=[1-9]/.test(s1.out), `missing count: ${s1.out}`);
  must(s1.out.includes("missing=libonnxruntime.dylib"), `first missing: ${s1.out}`);

  const d1 = await run(env, ["--ocr-download"]);
  must(d1.out.includes("ocr.download=0"), `download status: ${d1.out}\n${d1.err}`);
  const d2 = await run(env, ["--ocr-status"]);
  must(d2.out.includes("modelsReady=1 runtimeReady=1 missingCount=0"), `ready after download: ${d2.out}`);
  for (const name of Object.keys(modelFiles)) {
    must(existsSync(join(ocrDir, name)), `downloaded ${name}`);
    const data = readFileSync(join(ocrDir, name));
    must(data.length === modelFiles[name].length, `size ${name}`);
  }
  must(
    readdirSync(ocrDir).every((name) => !name.includes(".tmp.")),
    "no leftover temp files",
  );

  const r1 = await run(env, ["--ocr-page", "1", "2.0"]);
  must(r1.out.includes("ocr.recognize=6"), `fake runtime should fail unsupported: ${r1.out}`);
  must(r1.out.includes("error="), `error text present: ${r1.out}`);

  const badManifest = join(dir, "manifest-bad.json");
  writeManifest(badManifest, base, true);
  const badDir = join(dir, "ocr-bad");
  const b1 = await run(
    { ...env, SUMATRA_OCR_DIR: badDir, SUMATRA_OCR_MANIFEST: badManifest },
    ["--ocr-download"],
  );
  must(b1.out.includes("ocr.download=5"), `checksum mismatch should fail: ${b1.out}`);
  must(b1.out.includes("checksum mismatch for PP-OCRv6_det_tiny.onnx"), `checksum error: ${b1.out}`);
  must(!existsSync(join(badDir, "PP-OCRv6_det_tiny.onnx")), "mismatched file not moved into place");

  const m1 = await run(
    { ...env, SUMATRA_OCR_MANIFEST: join(dir, "no-such-manifest.json") },
    ["--ocr-status"],
  );
  must(m1.out.includes("manifest not found"), `missing manifest error: ${m1.out}`);

  console.log("core step5: ocr models and recognition guard OK");
} finally {
  server.stop(true);
  rmSync(dir, { recursive: true, force: true });
}
