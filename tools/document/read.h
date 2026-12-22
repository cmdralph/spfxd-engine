// Reads the lines of one object. parse.c does so for whole files, piece.c for single objects and fields.
#ifndef DOC_READ_H
#define DOC_READ_H

#include "document/scan.h"

#define DOC_MAX_REPORTS 100 // For one file. A last one says how many more there were.

// An object, or a field, that has been cut out but still points into the text.
typedef struct doc_reader {
  const doc_context *context;
  spfx_allocator allocator;
  doc_tree *tree;
  const char *path; // NULL for text that doesn't come from a file; its problems go to why.
  char *why;
  bas_arena *arena; // For keys.
  doc_scan scan;
  doc_text key;
  bool silent;
  int reports;
  BAS_ARRAY(doc_object *) objects; // In file order.
  BAS_ARRAY(doc_object *) unnamed; // Those whose ID is missing or repeated.
  BAS_ARRAY(spfx_id) written;      // What each of those says instead.
} doc_reader;

typedef struct doc_header {
  spfx_str name; // The normal key between the brackets, in the scratch key.
  spfx_str kind;
  spfx_id id;
  bool is_object;
  size_t start, end; // The whole line.
  size_t close;      // Just after the "]".
} doc_header;

void doc_reader_free(doc_reader *reader);
void doc_report(doc_reader *reader, spfx_diag diag, const char *format, ...) SPFX_PRINTF(3, 4);
// Reports a problem that makes an object unreadable, but only the first one: the rest are often its echo.
void doc_damage(doc_reader *reader, doc_object *object, bool limit, int line, int column, const char *why);
// True for text that is not UTF-8. Moves *line on to the first bad line.
bool doc_find_bad_utf8(spfx_str text, int *line);
spfx_str doc_slice(const doc_reader *reader, size_t from, size_t to);
// Copies a key into the arena, below a group if that isn't empty.
spfx_str doc_keep_key(doc_reader *reader, spfx_str group, spfx_str key);

// Read one field or one header at the start of a line that isn't blank. above is where its comments start and
// group the name of the [group] it stands in, or empty. False with the reason in the scan.
bool doc_read_entry(doc_reader *reader, size_t above, spfx_str group, doc_entry *out);
bool doc_read_header(doc_reader *reader, bool after_object, doc_header *out);
// The entry for a header that names a group.
doc_entry doc_group_entry(doc_reader *reader, size_t above, const doc_header *header, int line);
// Reads fields up to the next object or the end. False at the end; else next is that object's header. *above
// is where the bytes after the last field start. block is where the object starts, for the limit.
bool doc_read_entries(doc_reader *reader, doc_object *object, size_t block, size_t *above, doc_header *next);
// Checks an object's text with tomlc17 and its values with the schema. fields is where the fields start, end
// where they end. A damaged object keeps the fields that can be read alone.
void doc_check_object(doc_reader *reader, doc_object *object, size_t block, size_t fields, size_t end,
                      int block_line, int fields_line);

#endif
