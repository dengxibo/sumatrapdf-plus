import { copyFileSync, mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const verify = join(import.meta.dir, "../../out/macos-dbg64/sumatra-core-verify");
const fixture = join(import.meta.dir, "fixtures/settings-windows.txt");
const sampleDoc = join(import.meta.dir, "fixtures/three-pages.pdf");

function runVerify(settingsPath: string, extra: string[]): string {
  const proc = Bun.spawnSync([verify, sampleDoc, ...extra], {
    env: { ...process.env, SUMATRA_SETTINGS_PATH: settingsPath },
    stdout: "pipe",
    stderr: "pipe",
  });
  if (proc.exitCode !== 0) {
    throw new Error(`verify failed: ${proc.stderr.toString()}`);
  }
  return proc.stdout.toString();
}

function assertField(output: string, key: string, expected: string): void {
  const line = output.split("\n").find((l) => l.startsWith(`${key}=`));
  if (!line) throw new Error(`missing ${key} in output`);
  const actual = line.slice(key.length + 1);
  if (actual !== expected) throw new Error(`${key}: expected "${expected}", got "${actual}"`);
}

const dir = mkdtempSync(join(tmpdir(), "sumatra-settings-"));
try {
  const settingsPath = join(dir, "SumatraPDF-settings.txt");
  copyFileSync(fixture, settingsPath);

  const first = runVerify(settingsPath, [
    "--settings-dump",
    "--settings-resolve-font",
    "Missing Windows Font",
    "--settings-save",
  ]);
  assertField(first, "settings.UiLanguage", "zh-CN");
  assertField(first, "settings.TreeFontName", "Missing Windows Font");
  assertField(first, "settings.Theme", "Dark-Dracula");
  assertField(first, "settings.font", "Missing Windows Font -> PingFang SC");
  assertField(first, "settings.save", "OK");

  const savedOnce = readFileSync(settingsPath, "utf8");
  if (!savedOnce.includes("UnknownFutureField = keep-this-value")) {
    throw new Error("unknown field was dropped");
  }
  const viewerLine = savedOnce.split(/\r?\n/).find((l) => l.includes('C:\\Program Files\\Viewer\\viewer.exe "%1"'));
  if (!viewerLine) throw new Error("external viewer command line was not preserved");
  if (!savedOnce.includes("TreeFontName = Missing Windows Font")) {
    throw new Error("TreeFontName was rewritten");
  }
  if (!savedOnce.includes("UiLanguage = zh-CN")) {
    throw new Error("UiLanguage was not normalized to zh-CN");
  }
  const winPosLine = savedOnce.split(/\r?\n/).find((l) => l.startsWith("WindowPos = "));
  if (!winPosLine) throw new Error("WindowPos missing");
  const rect = winPosLine.split("=")[1].trim().split(/\s+/).map(Number);
  const [sx, sy, sw, sh] = first
    .split("\n")
    .find((l) => l.startsWith("settings.rect.WindowPos="))!
    .split("=")[1]
    .trim()
    .split(/\s+/)
    .slice(1)
    .map(Number);
  if (rect.length < 4 || rect[2] < 200 || rect[3] < 150 || rect[0] < sx - 1 || rect[1] < sy - 1) {
    throw new Error(`WindowPos not normalized: ${winPosLine}`);
  }
  if (rect[0] + rect[2] > sx + sw + 200 || rect[1] + rect[3] > sy + sh + 200) {
    throw new Error(`WindowPos out of screen bounds: ${winPosLine}`);
  }
  const timeLine = savedOnce.split(/\r?\n/).find((l) => l.startsWith("TimeOfLastUpdateCheck = "));
  if (!timeLine || !timeLine.includes("30680000") || !timeLine.includes("1500000000")) {
    throw new Error("time field not preserved in FILETIME format");
  }
  if (!savedOnce.includes("Name = 第二页书签")) {
    throw new Error("favorite fixture entry was not preserved");
  }

  runVerify(settingsPath, ["--settings-save"]);
  const savedTwice = readFileSync(settingsPath, "utf8");
  if (savedOnce !== savedTwice) {
    throw new Error("settings read/write is not stable across two saves");
  }
  console.log("settings compat: OK");
} finally {
  rmSync(dir, { recursive: true, force: true });
}
