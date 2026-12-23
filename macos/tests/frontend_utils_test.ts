import { decodeTile, normalizeError } from "../web/src/api";
import { buildSelectionText, hitTestChar, inversePoint, selectionLineRects, transformRect } from "../web/src/geometry";
import type { PageGeometryCacheEntry, TextGeometry } from "../web/src/types";

function must(cond: unknown, message: string): asserts cond {
  if (!cond) throw new Error(message);
}

function tileBuffer(width: number, height: number, pixel: [number, number, number, number]): ArrayBuffer {
  const bytes = new Uint8Array(16 + width * height * 4);
  bytes.set([0x54, 0x49, 0x4c, 0x45]);
  const view = new DataView(bytes.buffer);
  view.setInt32(4, width, true);
  view.setInt32(8, height, true);
  view.setInt32(12, width * 4, true);
  for (let i = 0; i < width * height; i++) {
    bytes.set(pixel, 16 + i * 4);
  }
  return bytes.buffer;
}

const geometry: TextGeometry = {
  text: "Hi\nyo",
  chars: [
    { rect: { x: 10, y: 20, width: 8, height: 12 }, byteOffset: 0, byteLength: 1 },
    { rect: { x: 18, y: 20, width: 4, height: 12 }, byteOffset: 1, byteLength: 1 },
    { rect: { x: 0, y: 0, width: 0, height: 0 }, byteOffset: 2, byteLength: 1 },
    { rect: { x: 10, y: 40, width: 8, height: 12 }, byteOffset: 3, byteLength: 1 },
    { rect: { x: 18, y: 40, width: 8, height: 12 }, byteOffset: 4, byteLength: 1 },
  ],
};
const entry: PageGeometryCacheEntry = {
  geometry,
  bytes: new TextEncoder().encode(geometry.text),
};

const tile = decodeTile(tileBuffer(2, 1, [10, 20, 30, 255]));
must(tile.width === 2 && tile.height === 1 && tile.rgba.length === 8, "tile dimensions");
must(tile.rgba[0] === 10 && tile.rgba[1] === 20 && tile.rgba[2] === 30 && tile.rgba[3] === 255, "tile pixels");
let threw = false;
try {
  decodeTile(new Uint8Array([1, 2, 3]));
} catch {
  threw = true;
}
must(threw, "invalid tile must throw");

const wrongPassword = normalizeError(JSON.stringify({ code: 8, message: "password required" }));
must(wrongPassword.code === 8 && wrongPassword.message === "password required", "structured error parse");
must(normalizeError("boom").code === 7, "string error fallback");

must(hitTestChar(geometry, 12, 24) === 0, "hit test inside first char");
must(hitTestChar(geometry, 20, 24) === 1, "hit test nearest char");
must(buildSelectionText(entry, 0, 4) === "Hi\nyo", "selection text preserves newline");
must(buildSelectionText(entry, 0, 1) === "Hi", "selection text single line");
const lines = selectionLineRects(geometry.chars, 0, 4);
must(lines.length === 2, "selection merges into two line rects");
must(lines[0].x === 10 && lines[0].width === 12 && lines[0].y === 20, "first line rect");
must(lines[1].x === 10 && lines[1].width === 16 && lines[1].y === 40, "second line rect");

const rotated = transformRect(90, 100, 200, { x: 10, y: 20, width: 30, height: 40 }, 2);
must(rotated.x === 280 && rotated.y === 20 && rotated.width === 80 && rotated.height === 60, "rotate 90 rect");
const transformedPoint = transformRect(90, 100, 200, { x: 15, y: 25, width: 0, height: 0 }, 2);
const back = inversePoint(90, 100, 200, transformedPoint.x, transformedPoint.y, 2);
must(Math.abs(back.x - 15) < 0.001 && Math.abs(back.y - 25) < 0.001, "inverse point 90");
const point = { x: 13, y: 27 };
const rect = { x: 10, y: 20, width: 30, height: 40 };
for (const rotation of [0, 90, 180, 270]) {
  const r = transformRect(rotation, 100, 200, rect, 1);
  const p = transformRect(rotation, 100, 200, { x: point.x, y: point.y, width: 0, height: 0 }, 1);
  const inv = inversePoint(rotation, 100, 200, p.x, p.y, 1);
  must(Math.abs(inv.x - point.x) < 0.001 && Math.abs(inv.y - point.y) < 0.001, `inverse rotation ${rotation}`);
  must(r.width > 0 && r.height > 0, `rect visible rotation ${rotation}`);
}

console.log("frontend utils: OK");
