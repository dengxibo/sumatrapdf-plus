// Copyright 2026 Authors of SumatraPDF
// License: GPLv3
// Convert classic OLE .doc (and similar) via Microsoft Word COM when
// Word is installed. Read-only viewing path — never edits the source file.

#pragma once

// Returns a temporary viewing .pdf or a converted .docx fallback
// (caller frees with str::Free), or nullptr if automation/conversion fails.
// outErr may receive a short English reason (optional, static/owned by caller buffer).
char* ConvertOleOfficeToDocx(const char* srcPath, char* errOut, int errOutLen);

// True if path is the process-wide cached Word conversion output (do not delete yet).
bool IsCachedOleOfficeDocx(const char* path);

// Drop the cached conversion mapping so the next open converts the file again.
// Does not delete the temporary output; the engine that holds it frees it.
void ForgetCachedOleOfficeDocx(const char* srcPath);
