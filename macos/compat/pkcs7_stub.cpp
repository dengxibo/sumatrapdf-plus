extern "C" {
#include <mupdf/fitz.h>
#include <mupdf/pdf.h>
}

extern "C" pdf_pkcs7_verifier* pkcs7_windows_new_verifier(fz_context* ctx) {
    (void)ctx;
    return nullptr;
}
