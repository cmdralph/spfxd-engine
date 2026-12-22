// Feeds arbitrary bytes to the script payload reader. A payload is either refused with one explanation or can
// be read completely.
#include "script/script.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void count_report(void *user, const spfx_diag *diag) {
  if (diag->code && diag->message && diag->message[0]) ++*(int *)user;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  int reports = 0;
  scr_blob blob;
  bool ok = scr_blob_open((spfx_bytes){data, size}, (spfx_diag_sink){count_report, &reports}, &blob);
  if (reports != (ok ? 0 : 1)) __builtin_trap();
  if (!ok) return 0;

  // Reading every string and record lets the sanitizer see an offset the checks let through.
  volatile size_t seen = strlen(blob.path);
  for (size_t i = 0; i < blob.code.len; i++) seen += ((const uint8_t *)blob.code.ptr)[i];
  for (uint32_t i = 0; i < blob.field_count; i++) {
    spfx_script_field field = scr_blob_field(&blob, i);
    if (!scr_field_size(&field)) __builtin_trap();
    seen += strlen(scr_blob_string(&blob, field.name)) + strlen(scr_blob_string(&blob, field.was)) +
            strlen(scr_blob_string(&blob, field.text)) + strlen(scr_blob_string(&blob, field.asset_kind));
    for (uint32_t k = 0; k < field.choice_count; k++)
      seen += strlen(scr_blob_choice(&blob, field.first_choice + k));
  }
  for (uint32_t i = 0; i < blob.need_count; i++) seen += strlen(scr_blob_need(&blob, i));
  for (uint32_t i = 0; i < blob.line_count; i++)
    seen += strlen(scr_blob_string(&blob, scr_blob_line(&blob, i).label));
  return 0;
}
