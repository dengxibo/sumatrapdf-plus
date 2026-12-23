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

async function run(settingsPath: string, args: string[]) {
  const proc = Bun.spawn([verify, book, ...args], {
    env: { ...process.env, SUMATRA_SETTINGS_PATH: settingsPath },
    stdout: "pipe",
    stderr: "pipe",
  });
  const [out, err] = await Promise.all([new Response(proc.stdout).text(), new Response(proc.stderr).text()]);
  const code = await proc.exited;
  return { code, out, err };
}

const server = Bun.serve({
  hostname: "127.0.0.1",
  port: 0,
  fetch(req) {
    const url = new URL(req.url);
    if (url.pathname === "/ping") {
      return new Response("pong", { status: 200, headers: { "Content-Type": "text/plain" } });
    }
    if (url.pathname === "/echo" && req.method === "POST") {
      return new Response(
        JSON.stringify({ body: "ok", method: req.method, auth: req.headers.get("x-test") || "" }),
        { status: 201, headers: { "Content-Type": "application/json" } },
      );
    }
    if (url.pathname === "/fail") {
      return new Response("bad", { status: 500 });
    }
    if (url.pathname === "/update.txt") {
      const base = `http://127.0.0.1:${server.port}`;
      return new Response(
        `[SumatraPDF]\nLatest: 3.7.174\nDmgUrl: ${base}/app.dmg\nNotes: New version available\nNotesZh: 新版本可用\n`,
        { status: 200, headers: { "Content-Type": "text/plain; charset=utf-8" } },
      );
    }
    if (url.pathname === "/app.dmg") {
      return new Response(new Uint8Array([1, 2, 3, 4, 5, 6, 7, 8]), {
        status: 200,
        headers: { "Content-Type": "application/octet-stream" },
      });
    }
    return new Response("not found", { status: 404 });
  },
});

const dir = mkdtempSync(join(tmpdir(), "sumatra-step4-http-"));
try {
  const settingsPath = join(dir, "settings.txt");
  copyFileSync(settingsFixture, settingsPath);
  const base = `http://127.0.0.1:${server.port}`;

  const r1 = await run(settingsPath, ["--http-get", `${base}/ping`]);
  must(r1.code === 0, `http get failed: ${r1.err}`);
  must(r1.out.includes("http.get=0 status=200"), `http get status: ${r1.out}`);
  must(r1.out.includes("http.body=pong"), `http get body: ${r1.out}`);

  const r2 = await run(settingsPath, [
    "--http-headers",
    '{"X-Test":"secret"}',
    "--http-post",
    `${base}/echo`,
    '{"hello":"world"}',
  ]);
  must(r2.out.includes("http.post=0 status=201"), `http post: ${r2.out}`);
  must(r2.out.includes('"auth":"secret"'), `http post header: ${r2.out}`);

  const r3 = await run(settingsPath, ["--http-get", `${base}/fail`]);
  must(r3.out.includes("http.get=0 status=500"), `http non-2xx returns response: ${r3.out}`);

  const r4 = await run(settingsPath, ["--http-get", "http://127.0.0.1:1/nope"]);
  must(r4.out.includes("http.get=5"), `network failure error code: ${r4.out}`);

  const dmgPath = join(dir, "update.dmg");
  const r5 = await run(settingsPath, ["--http-download", `${base}/app.dmg`, dmgPath]);
  must(r5.out.includes("http.download=0 status=200"), `download: ${r5.out}`);
  must(existsSync(dmgPath), "downloaded file exists");
  must(readFileSync(dmgPath).length === 8, "downloaded file size");

  const r6 = await run(settingsPath, ["--update-check", `${base}/update.txt`, "3.7.173"]);
  must(r6.out.includes("update.rc=0 hasUpdate=1"), `update newer: ${r6.out}`);
  must(r6.out.includes("latest=3.7.174"), "latest version");
  must(r6.out.includes(`url=${base}/app.dmg`), "dmg url");
  must(r6.out.includes("notesZh=新版本可用"), "chinese notes");

  const r7 = await run(settingsPath, ["--update-check", `${base}/update.txt`, "3.7.174"]);
  must(r7.out.includes("update.rc=0 hasUpdate=0"), `update same: ${r7.out}`);

  const r8 = await run(settingsPath, ["--update-check", `${base}/missing-feed`, "3.7.173"]);
  must(r8.out.includes("update.rc=5"), `update missing feed: ${r8.out}`);

  console.log("core step4: http and update check OK");
} finally {
  server.stop(true);
  rmSync(dir, { recursive: true, force: true });
}
