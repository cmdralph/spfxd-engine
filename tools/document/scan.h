// Finds keys, and where values end, without understanding them. tomlc17 then checks each piece, so this only
// has to agree with it about every text both accept.
#ifndef DOC_SCAN_H
#define DOC_SCAN_H

#include "document/model.h"

typedef struct doc_scan {
  const char *text;
  size_t at, end;
  size_t line_start;
  int line; // Of the byte at `at`.
  // Set by the function that returned false.
  char why[DOC_WHY_SIZE];
  int why_line, why_column;
  bool over_limit;
} doc_scan;

void doc_scan_start(doc_scan *scan, const char *text, size_t size);
// Records a failure at the current position and returns false.
bool doc_scan_fail(doc_scan *scan, const char *why);
// Moves to the first line that is neither blank nor a comment, or to the end.
bool doc_scan_blank_lines(doc_scan *scan);
void doc_scan_spaces(doc_scan *scan);
// Reads a dotted key and appends its normal spelling. parts may be NULL.
bool doc_scan_key(doc_scan *scan, doc_text *key, int *parts);
// Moves past one value.
bool doc_scan_value(doc_scan *scan);
// Moves past spaces, a comment and the line ending.
bool doc_scan_line_end(doc_scan *scan);
// Moves to the start of the next line, whatever is in between.
void doc_scan_skip_line(doc_scan *scan);

#endif
