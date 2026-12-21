import { copyFileSync, mkdirSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const verify = join(import.meta.dir, "../../out/macos-dbg64/sumatra-core-verify");
const fixtureDir = join(import.meta.dir, "fixtures");
const book = join(fixtureDir, "text-book.pdf");
const settingsFixture = join(fixtureDir, "settings-windows.txt");

function run(settingsPath: string, args: string[]) {
  const proc = Bun.spawnSync([verify, ...args], {
    env: { ...process.env, SUMATRA_SETTINGS_PATH: settingsPath, SUMATRA_TTS_NO_EDGE: "1" },
    stdout: "pipe",
    stderr: "pipe",
  });
  return { code: proc.exitCode, out: proc.stdout.toString(), err: proc.stderr.toString() };
}

function must(cond: unknown, msg: string): asserts cond {
  if (!cond) throw new Error(msg);
}

function buildEpub(dir: string, epubPath: string): void {
  const oebps = join(dir, "OEBPS");
  const meta = join(dir, "META-INF");
  mkdirSync(oebps, { recursive: true });
  mkdirSync(meta, { recursive: true });
  writeFileSync(join(dir, "mimetype"), "application/epub+zip");
  writeFileSync(
    join(meta, "container.xml"),
    `<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>`,
  );
  writeFileSync(
    join(oebps, "content.opf"),
    `<?xml version="1.0" encoding="utf-8"?><package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="uid"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="uid">urn:uuid:test</dc:identifier><dc:title>Media Book</dc:title><dc:language>zh-CN</dc:language></metadata><manifest><item id="c1" href="chapter1.xhtml" media-type="application/xhtml+xml" media-overlay="mo1"/><item id="mo1" href="smil1.smil" media-type="application/smil+xml"/><item id="a1" href="audio1.mp3" media-type="audio/mpeg"/></manifest><spine><itemref idref="c1"/></spine></package>`,
  );
  writeFileSync(
    join(oebps, "chapter1.xhtml"),
    `<?xml version="1.0" encoding="utf-8"?><html xmlns="http://www.w3.org/1999/xhtml"><body><p id="p1">第一段</p><p id="p2">第二段</p></body></html>`,
  );
  writeFileSync(
    join(oebps, "smil1.smil"),
    `<?xml version="1.0" encoding="utf-8"?><smil xmlns="http://www.w3.org/ns/SMIL" xmlns:epub="http://www.idpf.org/2007/ops" version="3.0"><body><par id="p1"><text src="chapter1.xhtml#p1"/><audio src="audio1.mp3" clipBegin="0.5s" clipEnd="1.5s"/></par><par id="p2"><text src="chapter1.xhtml#p2"/><audio src="audio1.mp3" clipBegin="1.5s" clipEnd="2.5s"/></par></body></smil>`,
  );
  writeFileSync(join(oebps, "audio1.mp3"), Buffer.from([0xff, 0xfb, 0x90, 0x64, 0, 0, 0, 0]));
  const zip = Bun.spawnSync(["zip", "-q", "-X", "-r", epubPath, "mimetype", "META-INF", "OEBPS"], { cwd: dir });
  must(zip.exitCode === 0, `zip epub failed: ${zip.stderr.toString()}`);
}

const dir = mkdtempSync(join(tmpdir(), "sumatra-step4-tts-"));
try {
  const settingsPath = join(dir, "settings.txt");
  copyFileSync(settingsFixture, settingsPath);

  const r1 = run(settingsPath, [book, "--tts-check"]);
  must(r1.code === 0, `tts check failed: ${r1.err}`);
  must(r1.out.includes("tts.startEmpty=1 state=0 stop=0"), `tts empty state check: ${r1.out}`);

  const r2 = run(settingsPath, [book, "--tts-voices"]);
  must(r2.code === 0, "tts voices failed");
  const voicesLine = r2.out.split("\n").find((l) => l.startsWith("tts.voices="));
  must(voicesLine, "voices output missing");
  const voices = JSON.parse(voicesLine.slice("tts.voices=".length)) as Array<{ id: string; name: string; language: string }>;
  must(Array.isArray(voices), "voices must be array");
  must(voices.length > 0, "expected at least one system voice");
  must(voices.every((v) => typeof v.id === "string" && typeof v.language === "string"), "voice fields");

  const epubDir = join(dir, "epub-src");
  const epubPath = join(dir, "media-book.epub");
  buildEpub(epubDir, epubPath);

  const r3 = run(settingsPath, [epubPath, "--media-overlays"]);
  must(r3.code === 0, `media overlays failed: ${r3.err}`);
  must(r3.out.includes("media.result=0 count=2"), `expected 2 media pars: ${r3.out}\nstderr: ${r3.err}`);
  must(r3.out.includes("begin:500 end:1500"), `clip first par: ${r3.out}`);
  must(r3.out.includes("begin:1500 end:2500"), `clip second par: ${r3.out}`);
  must(r3.out.includes("fragment:p1") && r3.out.includes("fragment:p2"), "text fragments");
  must(r3.out.includes("audio:OEBPS/audio1.mp3"), "audio path");

  const r4 = run(settingsPath, [book, "--media-overlays"]);
  must(r4.code === 0, "pdf media overlays failed");
  must(r4.out.includes("media.result=0 count=0"), "pdf has no media overlays");

  const r5 = run(settingsPath, [epubPath, "--media-play", "0", "--media-stop"]);
  must(r5.code === 0, `media play failed: ${r5.err}`);
  must(r5.out.includes("media.play=0"), `media play result: ${r5.out}`);
  must(r5.out.includes("media.stop=0"), "media stop result");

  const r6 = run(settingsPath, [book, "--media-play", "0"]);
  must(r6.code === 0, "media play on pdf should return error code in output");
  must(r6.out.includes("media.play=2"), `missing par should be not found: ${r6.out}`);

  console.log("core step4: tts and media overlays OK");
} finally {
  rmSync(dir, { recursive: true, force: true });
}
