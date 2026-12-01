/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */
#pragma once

const WCHAR* RegisterCustomTreeView();
bool TestCustomTreeView();
void DrawTreeExpandChevron(HDC dc, HWND hwnd, const RECT& bounds, bool expanded, COLORREF color);
