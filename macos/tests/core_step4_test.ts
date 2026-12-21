import { copyFileSync, mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const verify = join(import.meta.dir, "../../out/macos-dbg64/sumatra-core-verify");
const fixtureDir = join(import.meta.dir, "fixtures");
const book = join(fixtureDir, "text-book.pdf");
const settingsFixture = join(fixtureDir, "settings-windows.txt");

function run(settingsPath: string, args: string[]) {
  const proc = Bun.spawnSync([verify, ...args], {
    env: { ...process.env, SUMATRA_SETTINGS_PATH: settingsPath },
    stdout: "pipe",
    stderr: "pipe",
  });
  return { code: proc.exitCode, out: proc.stdout.toString(), err: proc.stderr.toString() };
}

function must(cond: unknown, msg: string): asserts cond {
  if (!cond) throw new Error(msg);
}

function field(out: string, key: string): string {
  const line = out.split("\n").find((l) => l.startsWith(`${key}=`));
  must(line, `missing ${key}\n${out}`);
  return line.slice(key.length + 1);
}

const dir = mkdtempSync(join(tmpdir(), "sumatra-step4-"));
try {
  const settingsPath = join(dir, "settings.txt");
  copyFileSync(settingsFixture, settingsPath);
  const workBook = join(dir, "book.pdf");
  copyFileSync(book, workBook);

  const r1 = run(settingsPath, [
    workBook,
    "--add-highlight",
    "1",
    "40",
    "40",
    "120",
    "20",
    "highlight text",
    "--annotations",
    "--save-annotations",
    "--annotations-dirty",
  ]);
  must(r1.code === 0, `add highlight failed: ${r1.err}`);
  must(r1.out.includes("annotation.add=0 id="), "annotation add result");
  must(field(r1.out, "annotations.dirty") === "0", "saved document has no dirty annotations");
  must(r1.out.includes("type:8"), "highlight type listed");
  must(r1.out.includes("content:highlight text"), "highlight content listed");

  const r2 = run(settingsPath, [workBook, "--annotations"]);
  must(r2.code === 0, "reopen saved annotations failed");
  must(field(r2.out, "annotations") === "0 count=1", "annotation persisted after save");
  must(r2.out.includes("type:8"), "persisted highlight type");
  const idMatch = /annot\[0\]=id:(\d+)/.exec(r2.out);
  must(idMatch, "annotation id in persisted output");
  const annotId = idMatch[1];

  const r3 = run(settingsPath, [workBook, "--update-annotation", annotId, "edited content", "--annotations"]);
  must(r3.code === 0, "update annotation failed");
  must(r3.out.includes("annotation.update=0"), "update result");
  must(r3.out.includes("content:edited content"), "updated content");

  const r4 = run(settingsPath, [workBook, "--delete-annotation", annotId, "--annotations"]);
  must(r4.code === 0, "delete annotation failed");
  must(r4.out.includes("annotation.delete=0"), "delete result");

  const r5 = run(settingsPath, [workBook, "--add-note", "1", "note body", "--annotations"]);
  must(r5.code === 0, "add note failed");
  must(r5.out.includes("annotation.add=0"), "note add result");
  must(r5.out.includes("content:note body"), "note content saved");
  must(r5.out.includes("type:0"), "note type");

  const r6 = run(settingsPath, [join(fixtureDir, "corrupt.pdf"), "--annotations"]);
  must(r6.code !== 0, "corrupt file still rejected");

  console.log("core step4: annotations OK");
} finally {
  rmSync(dir, { recursive: true, force: true });
}
