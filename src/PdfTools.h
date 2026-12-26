/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

struct MainWindow;

void ShowPdfBakeDialog(MainWindow* win);
void ShowPdfExtractTextDialog(MainWindow* win);
void ShowPdfCompressDialog(MainWindow* win);
void ShowPdfScanEnhanceDialog(MainWindow* win);
void ShowPdfDecompressDialog(MainWindow* win);
void ShowPdfDeletePageDialog(MainWindow* win);
void ShowPdfExtractPagesDialog(MainWindow* win);
void ShowPdfSelectPagesDialog(MainWindow* win);
void ShowPdfRotatePagesDialog(MainWindow* win, const Vec<int>* selectedPages = nullptr);
void RotatePdfPagesLeft(MainWindow* win, const Vec<int>& selectedPages);
void RotatePdfPagesRight(MainWindow* win, const Vec<int>& selectedPages);
void RefreshPdfRotatePagesTheme();
void ShowPdfEncryptDialog(MainWindow* win);
void ShowPdfDecryptDialog(MainWindow* win);
void ShowPdfRemovePermissionsDialog(MainWindow* win);
