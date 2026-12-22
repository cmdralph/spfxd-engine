// Sums typed into number fields: a refused one leaves the value alone, and an accepted one is finite and
// reads back as itself.
#include "ui/widgets.h"

#include <stdio.h>
#include <stdlib.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  const double untouched = -1234.5;
  double value = untouched, again = 0;
  if (!ui_expr_eval((spfx_str){(const char *)data, size}, &value)) {
    if (value != untouched) abort();
    return 0;
  }
  if (!isfinite(value)) abort();
  char text[64];
  snprintf(text, sizeof(text), "%.17g", value);
  if (!ui_expr_eval((spfx_str){text, strlen(text)}, &again) || again != value) abort();
  return 0;
}
