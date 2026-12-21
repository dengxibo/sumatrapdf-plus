#pragma once

#ifndef _WIN32

#ifdef __cplusplus
extern "C" {
#endif

fz_stream* fz_open_file_w(fz_context* ctx, const wchar_t* filename);
pdf_pkcs7_verifier* pkcs7_windows_new_verifier(fz_context* ctx);

#ifdef __cplusplus
}
#endif

#endif
