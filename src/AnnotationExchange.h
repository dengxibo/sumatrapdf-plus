/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

struct WindowTab;

// A JSON file that can be merged back into a PDF or an EPUB/MOBI/AZW book.
// Marks already present (same place, author, and text) are left as they are.
bool AnnotationExchangeExport(WindowTab* tab, HWND parent);
bool AnnotationExchangeMerge(WindowTab* tab, HWND parent);
