/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

// The caller checks the EPUB layout engine, including converted Kindle files.
// The HTML callback only processes images while this thread has pushed.

bool EpubFlattenedCutoutWanted();
void EpubFlattenedCutoutPush();
void EpubFlattenedCutoutPop();
