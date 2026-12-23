import { spawnSync } from "node:child_process";
import {
  chmodSync,
  cpSync,
  existsSync,
  mkdirSync,
  readFileSync,
  rmSync,
  symlinkSync,
  writeFileSync,
} from "node:fs";
import { join } from "node:path";

const root = join(import.meta.dir, "..");
const outDir = join(root, "out", "macos-rel64");
const appName = "SumatraPDF Plus";
const appPath = join(outDir, `${appName}.app`);
const distDir = join(root, "dist", "macos");
const skipBuild = process.argv.includes("--skip-build");

function run(cmd: string, args: string[], opts: { allowFail?: boolean } = {}): number {
  console.log(`$ ${cmd} ${args.join(" ")}`);
  const res = Bun.spawnSync([cmd, ...args], { cwd: root, stdout: "inherit", stderr: "inherit" });
  if (res.exitCode !== 0 && !opts.allowFail) {
    throw new Error(`${cmd} failed with exit code ${res.exitCode}`);
  }
  return res.exitCode ?? 1;
}

function version(): string {
  const versionHeader = readFileSync(join(root, "src", "Version.h"), "utf8");
  const m = versionHeader.match(/#define\s+CURR_VERSION\s+([0-9][0-9A-Za-z.]*)/);
  if (!m) throw new Error("CURR_VERSION not found in src/Version.h");
  return m[1];
}

function infoPlist(ver: string): string {
  const exts = ["pdf", "ofd", "epub", "xps", "oxps", "mobi", "azw", "azw3", "prc", "fb2", "cbz", "cbr", "djvu", "chm"];
  const docTypes = exts
    .map(
      (ext) => `      <dict>
        <key>CFBundleTypeExtensions</key>
        <array><string>${ext}</string></array>
        <key>CFBundleTypeName</key>
        <string>${ext.toUpperCase()} Document</string>
        <key>CFBundleTypeRole</key>
        <string>Viewer</string>
        <key>LSHandlerRank</key>
        <string>Alternate</string>
      </dict>`,
    )
    .join("\n");
  return `<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleDevelopmentRegion</key>
  <string>zh_CN</string>
  <key>CFBundleExecutable</key>
  <string>${appName}</string>
  <key>CFBundleIdentifier</key>
  <string>com.sumatrapdf.plus</string>
  <key>CFBundleInfoDictionaryVersion</key>
  <string>6.0</string>
  <key>CFBundleName</key>
  <string>${appName}</string>
  <key>CFBundleDisplayName</key>
  <string>${appName}</string>
  <key>CFBundleIconFile</key>
  <string>AppIcon</string>
  <key>CFBundlePackageType</key>
  <string>APPL</string>
  <key>CFBundleShortVersionString</key>
  <string>${ver}</string>
  <key>CFBundleVersion</key>
  <string>${ver}</string>
  <key>LSMinimumSystemVersion</key>
  <string>15.0</string>
  <key>NSHighResolutionCapable</key>
  <true/>
  <key>NSPrincipalClass</key>
  <string>NSApplication</string>
  <key>CFBundleDocumentTypes</key>
  <array>
${docTypes}
  </array>
</dict>
</plist>
`;
}

const ver = version();
if (!skipBuild) {
  run("bun", ["macos/build.ts", "--release"]);
  run("cargo", [
    "build",
    "--release",
    "--features",
    "custom-protocol",
    "--manifest-path",
    "macos/src-tauri/Cargo.toml",
  ]);
}

const rustBin = join(root, "macos", "src-tauri", "target", "release", "sumatra-reader");
if (!existsSync(rustBin)) {
  throw new Error(`missing release binary: ${rustBin}`);
}

rmSync(appPath, { recursive: true, force: true });
const contentsDir = join(appPath, "Contents");
const macosDir = join(contentsDir, "MacOS");
const resourcesDir = join(contentsDir, "Resources");
mkdirSync(macosDir, { recursive: true });
mkdirSync(resourcesDir, { recursive: true });
cpSync(rustBin, join(macosDir, appName));
chmodSync(join(macosDir, appName), 0o755);
writeFileSync(join(contentsDir, "Info.plist"), infoPlist(ver));
cpSync(join(root, "macos", "resources", "ocr-models.json"), join(resourcesDir, "ocr-models.json"));
cpSync(join(root, "macos", "resources", "ocr"), join(resourcesDir, "ocr"), { recursive: true });
cpSync(join(root, "macos", "resources", "icon.icns"), join(resourcesDir, "AppIcon.icns"));

const signIdentity = process.env.SIGN_IDENTITY || "-";
const signArgs = ["--force", "--sign", signIdentity];
if (signIdentity !== "-") {
  signArgs.push("--options", "runtime", "--timestamp");
}
run("codesign", [...signArgs, join(resourcesDir, "ocr", "libonnxruntime.dylib")]);
run("codesign", [...signArgs, appPath]);
run("codesign", ["--verify", "--strict", "--verbose=2", appPath]);

mkdirSync(distDir, { recursive: true });
const dmgPath = join(distDir, `SumatraPDF-Plus-${ver}-arm64.dmg`);
const stagingDir = join(outDir, "dmg-staging");
rmSync(stagingDir, { recursive: true, force: true });
mkdirSync(stagingDir, { recursive: true });
cpSync(appPath, join(stagingDir, `${appName}.app`), { recursive: true });
symlinkSync("/Applications", join(stagingDir, "Applications"));
writeFileSync(
  join(stagingDir, "安装说明.txt"),
  `${appName} ${ver}\n\n1. 将 ${appName}.app 拖到 Applications 文件夹。\n2. 首次打开如被 Gatekeeper 拦截，请在“系统设置 > 隐私与安全性”中允许打开。\n3. OCR 运行库和 tiny 模型已随应用预置，small 模型可在“工具 > OCR 模型状态”中从 ModelScope 下载。\n`,
);
rmSync(dmgPath, { force: true });
run("hdiutil", [
  "create",
  "-volname",
  `${appName} ${ver}`,
  "-srcfolder",
  stagingDir,
  "-ov",
  "-format",
  "UDZO",
  dmgPath,
]);

const appleId = process.env.APPLE_ID;
const teamId = process.env.APPLE_TEAM_ID;
const password = process.env.APPLE_APP_PASSWORD;
const keychainProfile = process.env.NOTARY_PROFILE;
const canNotarize = Boolean(keychainProfile || (appleId && teamId && password));
if (canNotarize) {
  if (signIdentity !== "-") {
    run("codesign", ["--force", "--sign", signIdentity, "--timestamp", dmgPath]);
  }
  const submitArgs = ["notarytool", "submit", dmgPath, "--wait"];
  if (keychainProfile) {
    submitArgs.push("--keychain-profile", keychainProfile);
  } else {
    submitArgs.push("--apple-id", appleId!, "--team-id", teamId!, "--password", password!);
  }
  run("xcrun", submitArgs);
  run("xcrun", ["stapler", "staple", dmgPath]);
  run("xcrun", ["stapler", "validate", dmgPath]);
} else {
  console.log("notarization skipped: set NOTARY_PROFILE or APPLE_ID/APPLE_TEAM_ID/APPLE_APP_PASSWORD");
}
console.log(`package done: ${dmgPath}`);
