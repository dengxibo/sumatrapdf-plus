/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

// Highlight decoded fenced-code source. lang is the fence info string
// and may be empty. Returns HTML with escaped text and highlight spans,
// or nullptr to keep a plain escaped block.
char* MdHighlightToHtml(const char* lang, const char* source);
void MdHighlightFree(char* html);
