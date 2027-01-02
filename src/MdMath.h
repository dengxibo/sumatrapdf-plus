/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

// Convert a LaTeX math fragment to HTML that MuPDF can lay out.
// display selects a centered block. Returns nullptr when the fragment
// cannot be rendered; the caller then keeps the original source.
char* MdMathToHtml(const char* latex, bool display);
void MdMathFree(char* html);
