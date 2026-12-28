// Builds SumatraPDF-Plus-install.exe: a Program Files setup that unpacks the
// complete program, including the slim offline dictionary.
//
//   bun cmd/build-installer.ts

import { copyFileSync, cpSync, existsSync, mkdirSync, readFileSync, rmSync, writeFileSync, statSync } from "node:fs";
import { join } from "node:path";
import { detectVisualStudio2026 } from "./util";

const root = join(import.meta.dir, "..");
const rel64 = join(root, "out", "rel64");
const stage = join(root, "out", "installer-stage");
const stub = join(root, "out", "installer-stub.exe");
const payload = join(root, "out", "installer-payload.zip");
const output = join(rel64, "SumatraPDF-Plus-install.exe");

function versionFromHeader(): string {
  const text = readFileSync(join(root, "src", "Version.h"), "utf8");
  const m = text.match(/#define CURR_VERSION ([0-9.]+)/);
  if (!m) {
    throw new Error("CURR_VERSION missing from src/Version.h");
  }
  return m[1];
}

function requirePath(path: string) {
  if (!existsSync(path)) {
    throw new Error(`missing ${path}`);
  }
}

async function run(cmd: string[], cwd = root) {
  const proc = Bun.spawn(cmd, { cwd, stdout: "inherit", stderr: "inherit" });
  const code = await proc.exited;
  if (code !== 0) {
    throw new Error(`${cmd[0]} failed with exit code ${code}`);
  }
}

function stagePayload() {
  rmSync(stage, { recursive: true, force: true });
  mkdirSync(stage, { recursive: true });
  const exe = join(rel64, "SumatraPDF-Plus.exe");
  requirePath(exe);
  copyFileSync(exe, join(stage, "SumatraPDF-Plus.exe"));
  for (const name of ["fonts", "ocr", "opencc", "dict"]) {
    const src = join(rel64, name);
    requirePath(src);
    cpSync(src, join(stage, name), { recursive: true });
  }
  const runtimeCandidates = [
    join(rel64, "tts", "runtime"),
    join(root, "out", "dbg64", "tts", "runtime"),
  ];
  const runtime = runtimeCandidates.find((p) => existsSync(p));
  if (!runtime) {
    throw new Error("missing tts/runtime for the installer payload");
  }
  cpSync(runtime, join(stage, "tts", "runtime"), { recursive: true });
  const readme = join(rel64, "readme.txt");
  if (existsSync(readme)) {
    copyFileSync(readme, join(stage, "readme.txt"));
  }
  requirePath(join(stage, "dict", "SumatraDict.idx"));
  requirePath(join(stage, "dict", "SumatraDictAudio.dat"));
  const audioSize = statSync(join(stage, "dict", "SumatraDictAudio.dat")).size;
  if (audioSize > 50 * 1024 * 1024) {
    throw new Error(`dictionary audio is still ${audioSize} bytes; run cmd/slim-dict-audio.py first`);
  }
}

async function compileStub(version: string) {
  const { vsRoot } = detectVisualStudio2026();
  const vcvars = join(vsRoot, "VC", "Auxiliary", "Build", "vcvars64.bat");
  requirePath(vcvars);
  const src = join(root, "cmd", "plus-installer.cpp");
  const rc = join(root, "cmd", "plus-installer.rc");
  const res = join(root, "out", "plus-installer.res");
  const bat = join(root, "out", "build-installer-stub.bat");
  writeFileSync(
    bat,
    [
      "@echo off",
      `call "${vcvars}"`,
      `rc /nologo /8 /fo "${res}" "${rc}"`,
      "if errorlevel 1 exit /b 1",
      `cl /nologo /O2 /EHsc /utf-8 /DUNICODE /D_UNICODE /DPLUS_VERSION=\\"${version}\\" /Fe:"${stub}" "${src}" "${res}" /link /SUBSYSTEM:WINDOWS`,
      "if errorlevel 1 exit /b 1",
      "",
    ].join("\r\n"),
  );
  await run(["cmd.exe", "/d", "/c", bat], join(root, "out"));
}

async function zipPayload() {
  rmSync(payload, { force: true });
  await run([
    "powershell.exe",
    "-NoProfile",
    "-Command",
    `Compress-Archive -Path '${stage}\\*' -DestinationPath '${payload}' -CompressionLevel Optimal`,
  ]);
}

function appendPayload() {
  const stubBytes = readFileSync(stub);
  const zipBytes = readFileSync(payload);
  const footer = Buffer.alloc(16);
  footer.writeBigUInt64LE(BigInt(zipBytes.length), 0);
  footer.write("SPPLUSPK", 8, "ascii");
  writeFileSync(output, Buffer.concat([stubBytes, zipBytes, footer]));
  console.log(`wrote ${output} (${statSync(output).size} bytes)`);
}

async function main() {
  const version = versionFromHeader();
  stagePayload();
  await compileStub(version);
  await zipPayload();
  appendPayload();
}

await main();
