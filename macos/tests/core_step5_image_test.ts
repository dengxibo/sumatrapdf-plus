import { copyFileSync, existsSync, mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const verify = join(import.meta.dir, "../../out/macos-dbg64/sumatra-core-verify");
const fixtureDir = join(import.meta.dir, "fixtures");
const book = join(fixtureDir, "text-book.pdf");
const settingsFixture = join(fixtureDir, "settings-windows.txt");

function must(cond: unknown, msg: string): asserts cond {
  if (!cond) throw new Error(msg);
}

function run(settingsPath: string, args: string[]) {
  const proc = Bun.spawnSync([verify, book, ...args], {
    env: { ...process.env, SUMATRA_SETTINGS_PATH: settingsPath },
    stdout: "pipe",
    stderr: "pipe",
  });
  return { code: proc.exitCode, out: proc.stdout.toString(), err: proc.stderr.toString() };
}

function pngSize(path: string) {
  const data = readFileSync(path);
  must(data.length > 24 && data[1] === 0x50 && data[2] === 0x4e, "png signature");
  return { width: data.readUInt32BE(16), height: data.readUInt32BE(20) };
}

const dir = mkdtempSync(join(tmpdir(), "sumatra-step5-image-"));
try {
  const settingsPath = join(dir, "settings.txt");
  copyFileSync(settingsFixture, settingsPath);

  const pngPath = join(dir, "page1.png");
  const r1 = run(settingsPath, ["--save-image", "1", pngPath, "0", "1", "0", "0", "0", "0", "90"]);
  must(r1.out.includes("image.save=0"), `png save: ${r1.out}`);
  must(existsSync(pngPath), "png exists");
  const size = pngSize(pngPath);
  must(size.width === 300 && size.height === 400, `png size ${size.width}x${size.height}`);

  const jpgPath = join(dir, "crop.jpg");
  const r2 = run(settingsPath, ["--save-image", "1", jpgPath, "1", "2", "20", "20", "100", "60", "85"]);
  must(r2.out.includes("image.save=0"), `jpeg crop save: ${r2.out}`);
  const jpg = readFileSync(jpgPath);
  must(jpg[0] === 0xff && jpg[1] === 0xd8, "jpeg signature");
  must(jpg.length > 500, "jpeg has content");

  const r3 = run(settingsPath, ["--save-image", "99", pngPath, "0", "1", "0", "0", "0", "0", "90"]);
  must(r3.out.includes("image.save=1"), `invalid page: ${r3.out}`);

  const r4 = run(settingsPath, ["--save-image", "1", pngPath, "9", "1", "0", "0", "0", "0", "90"]);
  must(r4.out.includes("image.save=1"), `invalid format: ${r4.out}`);

  console.log("core step5: image export OK");
} finally {
  rmSync(dir, { recursive: true, force: true });
}
