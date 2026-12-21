import type { CharBox, CoreRect, PageGeometryCacheEntry, TextGeometry } from "./types";

export function transformRect(
  rotation: number,
  pageWidth: number,
  pageHeight: number,
  rect: CoreRect,
  zoom: number,
): CoreRect {
  const rot = ((rotation % 360) + 360) % 360;
  let x = rect.x;
  let y = rect.y;
  let rw = rect.width;
  let rh = rect.height;
  if (rot === 90) {
    x = pageHeight - (y + rh);
    y = rect.x;
    rw = rect.height;
    rh = rect.width;
  } else if (rot === 180) {
    x = pageWidth - (x + rw);
    y = pageHeight - (y + rh);
  } else if (rot === 270) {
    x = rect.y;
    y = pageWidth - (rect.x + rect.width);
    rw = rect.height;
    rh = rect.width;
  }
  return { x: x * zoom, y: y * zoom, width: rw * zoom, height: rh * zoom };
}

export function inversePoint(
  rotation: number,
  pageWidth: number,
  pageHeight: number,
  cssX: number,
  cssY: number,
  zoom: number,
): { x: number; y: number } {
  const px = cssX / zoom;
  const py = cssY / zoom;
  const rot = ((rotation % 360) + 360) % 360;
  if (rot === 90) return { x: py, y: pageHeight - px };
  if (rot === 180) return { x: pageWidth - px, y: pageHeight - py };
  if (rot === 270) return { x: pageWidth - py, y: px };
  return { x: px, y: py };
}

export function selectionLineRects(chars: CharBox[], start: number, end: number): CoreRect[] {
  const rects: CoreRect[] = [];
  let cur: CoreRect | null = null;
  for (let i = start; i <= end && i < chars.length; i++) {
    const r = chars[i].rect;
    if (r.width <= 0 || r.height <= 0) continue;
    if (!cur) {
      cur = { ...r };
      continue;
    }
    const top = Math.max(cur.y, r.y);
    const bottom = Math.min(cur.y + cur.height, r.y + r.height);
    const minH = Math.min(cur.height, r.height);
    if (bottom - top >= minH * 0.5 && Math.abs(cur.y - r.y) < Math.max(cur.height, r.height)) {
      const left = Math.min(cur.x, r.x);
      const right = Math.max(cur.x + cur.width, r.x + r.width);
      const newTop = Math.min(cur.y, r.y);
      const newBottom = Math.max(cur.y + cur.height, r.y + r.height);
      cur = { x: left, y: newTop, width: right - left, height: newBottom - newTop };
    } else {
      rects.push(cur);
      cur = { ...r };
    }
  }
  if (cur) rects.push(cur);
  return rects;
}

export function hitTestChar(geometry: TextGeometry, px: number, py: number): number {
  const chars = geometry.chars;
  let best = -1;
  let bestDist = Number.POSITIVE_INFINITY;
  for (let i = 0; i < chars.length; i++) {
    const r = chars[i].rect;
    if (r.width <= 0 || r.height <= 0) continue;
    if (px >= r.x && px <= r.x + r.width && py >= r.y && py <= r.y + r.height) return i;
    const dx = px - (r.x + r.width / 2);
    const dy = py - (r.y + r.height / 2);
    const dist = dx * dx + dy * dy;
    if (dist < bestDist) {
      bestDist = dist;
      best = i;
    }
  }
  return best;
}

export function buildSelectionText(entry: PageGeometryCacheEntry, start: number, end: number): string {
  const chars = entry.geometry.chars;
  const bytes = entry.bytes;
  const decoder = new TextDecoder();
  let out = "";
  let prevTop: number | null = null;
  let prevHeight = 0;
  for (let i = start; i <= end && i < chars.length; i++) {
    const box = chars[i];
    const r = box.rect;
    const piece = decoder.decode(bytes.subarray(box.byteOffset, box.byteOffset + box.byteLength));
    if (piece === "\n" || piece === "\r\n") {
      out += "\n";
      prevTop = null;
      continue;
    }
    if (r.height > 0) {
      if (prevTop != null && Math.abs(r.y - prevTop) > Math.max(prevHeight, r.height) * 0.5) {
        if (!out.endsWith("\n")) out += "\n";
      }
      prevTop = r.y;
      prevHeight = r.height;
    }
    out += piece;
  }
  return out.replace(/[ \t]+$/gm, "");
}
