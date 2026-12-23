import { copyFileSync, mkdtempSync, readdirSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const verify = join(import.meta.dir, "../../out/macos-dbg64/sumatra-core-verify");
const fixtureDir = join(import.meta.dir, "fixtures");
const book = join(fixtureDir, "text-book.pdf");
const settingsFixture = join(fixtureDir, "settings-windows.txt");

function must(cond: unknown, msg: string): asserts cond {
  if (!cond) throw new Error(msg);
}

const dir = mkdtempSync(join(tmpdir(), "sumatra-step5-crash-"));
try {
  const settingsPath = join(dir, "settings.txt");
  copyFileSync(settingsFixture, settingsPath);
  const crashDir = join(dir, "crashes");
  const env = { ...process.env, SUMATRA_SETTINGS_PATH: settingsPath, SUMATRA_CRASH_LOG_DIR: crashDir };

  const proc = Bun.spawnSync([verify, book, "--crash-test"], { env, stdout: "pipe", stderr: "pipe" });
  must(proc.exitCode !== 0, "crash test process must terminate abnormally");
  const files = readdirSync(crashDir).filter((f) => f.startsWith("crash-") && f.endsWith(".log"));
  must(files.length === 1, `expected one crash log, got ${files.length}`);
  const report = readFileSync(join(crashDir, files[0]), "utf8");
  must(report.includes("signal: SIGSEGV"), "signal name in report");
  must(report.includes("backtrace:"), "backtrace in report");

  const listProc = Bun.spawnSync([verify, book, "--crash-logs"], { env, stdout: "pipe", stderr: "pipe" });
  const out = listProc.stdout.toString();
  must(listProc.exitCode === 0, `crash logs list failed: ${listProc.stderr.toString()}`);
  must(out.includes("crash.list=0 count=1"), `list count: ${out}`);
  must(out.includes(files[0]), "log name listed");
  must(out.includes("backtrace:"), "latest content read");

  console.log("core step5: crash logs OK");
} finally {
  rmSync(dir, { recursive: true, force: true });
}
