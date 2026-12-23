import { copyFileSync, mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const verify = join(import.meta.dir, "../../out/macos-dbg64/sumatra-core-verify");
const fixtureDir = join(import.meta.dir, "fixtures");
const book = join(fixtureDir, "text-book.pdf");
const encrypted = join(fixtureDir, "encrypted-book.pdf");
const corrupt = join(fixtureDir, "corrupt.pdf");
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

const dir = mkdtempSync(join(tmpdir(), "sumatra-step3-"));
try {
  const settingsPath = join(dir, "settings.txt");
  copyFileSync(settingsFixture, settingsPath);

  const r1 = run(settingsPath, [
    book,
    "--toc",
    "--search",
    "Sumatra",
    "--geometry",
    "1",
    "--add-bookmark",
    "1",
    "第一章",
    "--bookmarks",
    "--state-save",
    "2",
    "150%",
    "90",
    "--recent",
  ]);
  must(r1.code === 0, `open failed: ${r1.err}`);
  must(field(r1.out, "pages") === "3", "page count");
  must(field(r1.out, "toc.count") === "2", "toc count");
  must(field(r1.out, "search.hits") === "1", "search hits");
  must(r1.out.includes("search.hit[0] page=1"), "search hit page");
  must(r1.out.includes("geometry=0 chars="), "geometry status");
  must(r1.out.includes("Hello Sumatra Page One"), "geometry text");
  must(field(r1.out, "bookmark.add") === "0", "bookmark add");
  must(field(r1.out, "bookmarks") === "0 count=1", "bookmark list");
  must(r1.out.includes("bookmark[0]=page:1 name:第一章"), "bookmark content");
  must(field(r1.out, "state.save") === "0", "state save");
  must(field(r1.out, "state.persist") === "OK", "state persist");
  must(r1.out.includes("state=0 page=2 zoom=150% rot=90"), "state memory");
  must(r1.out.includes("recent=0 count="), "recent list");

  const saved = readFileSync(settingsPath, "utf8");
  must(saved.includes("Name = 第一章"), "bookmark persisted to settings file");
  must(saved.includes("Zoom = 150%"), "doc state persisted to settings file");
  must(saved.includes("UnknownFutureField = keep-this-value"), "unknown field preserved");

  const r2 = run(settingsPath, [book, "--bookmarks", "--recent"]);
  must(r2.code === 0, "reopen failed");
  must(r2.out.includes("state=0 page=2 zoom=150% rot=90"), "state restored on reopen");
  must(r2.out.includes("bookmark[0]=page:1 name:第一章"), "bookmark restored on reopen");

  const rEmpty = run(settingsPath, [book, "--search", "zzzz-not-found"]);
  must(rEmpty.code === 0 && field(rEmpty.out, "search.hits") === "0", "no-result search");

  const rThemeLight = run(settingsPath, [book, "--theme", "Light-Warm", "--theme-info"]);
  const lightHash = field(rThemeLight.out, "bitmap");
  must(rThemeLight.out.includes("dark=0"), "light theme info");
  const rThemeDark = run(settingsPath, [book, "--theme", "Dark-Dracula", "--theme-info"]);
  const darkHash = field(rThemeDark.out, "bitmap");
  must(rThemeDark.out.includes("theme.info=0 name=Dark-Dracula dark=1"), "dark theme info");
  must(lightHash !== darkHash, "dark theme must change rendered pixels");
  const rThemePersist = run(settingsPath, [book, "--theme-info"]);
  must(rThemePersist.out.includes("theme.info=0 name=Dark-Dracula dark=1"), "theme restored");

  const rEncNoPwd = run(settingsPath, [encrypted]);
  must(rEncNoPwd.code !== 0 && rEncNoPwd.err.includes("password required"), "encrypted requires password");
  const rEncWrong = run(settingsPath, [encrypted, "--password", "wrong"]);
  must(rEncWrong.code !== 0 && rEncWrong.err.includes("incorrect password"), "wrong password rejected");
  const rEncOk = run(settingsPath, [encrypted, "--password", "userpass"]);
  must(rEncOk.code === 0 && field(rEncOk.out, "pages") === "3", "decrypt with password");

  const rCorrupt = run(settingsPath, [corrupt]);
  must(rCorrupt.code !== 0 && rCorrupt.err.length > 0, "corrupt file rejected");

  console.log("core step3: OK");
} finally {
  rmSync(dir, { recursive: true, force: true });
}
