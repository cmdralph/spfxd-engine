// What draft.c, which puts unsaved edits back, and draft_keep.c, which writes them down, share.
#ifndef PRJ_DRAFT_H
#define PRJ_DRAFT_H

#include "project/project.h"

#define PRJ_NO_COPY "No copy could be made either: make sure the project folder can be written to."
#define PRJ_THEY_STAY                                                                                        \
  "No copy could be made in " PRJ_BACKUP_FOLDER                                                              \
  " either, so they stay in your user folder, and every start "                                              \
  "tries again."

// The text a document had when edits from a list were put into it. While it still reads so, nobody has worked
// on it here, and what another window says of it is newer.
typedef struct prj_put_back {
  spfx_id doc;
  tls_sha256 text;
  bool settled; // They were saved or taken back since.
} prj_put_back;

// Kept on a project that keeps its unsaved edits.
typedef struct prj_draft_state {
  char *root;              // Of the project, for the list. NULL if it can't be told.
  char own[PRJ_USER_NAME]; // The path of its list. "" if there is no user folder.
  // Items that can neither be put back nor copied now, and those of other windows that this one doesn't have
  // open. Both go into every new list.
  prj_draft waiting, carried;
  uint64_t waiting_seen;     // What the files looked like that they wait for, when they were last tried.
  uint64_t waiting_tried_ns; // When that was.
  bool waiting_unread;       // One waits for a file that is known but could not be read.
  BAS_ARRAY(prj_put_back) put_back;
  // Lists beside the project's own. They go once that one says what became of them.
  prj_draft_names taken;
  // Every list whose edits this window knows, and of these the ones that it has them from.
  prj_hashes known, sources;
  prj_hashes origins; // Those that were read at the open.
  tls_sha256 empty;   // Of the last list seen without edits. It does no harm if it stays.
  bool marked;        // This program left the mark in the project folder.
  bool stale_said;    // That an old list can't be removed.
} prj_draft_state;

prj_draft_state *prj_draft_state_of(const spfx_project *project);

// Notes that a list was read or written here.
void prj_draft_know(spfx_project *project, const tls_sha256 *hash);
// Notes that a document reads so because of edits that were put back.
void prj_draft_note_put_back(spfx_project *project, spfx_id doc, const void *text, size_t size);

// Puts a copy of an edited text where a person can find it, and says so. Without a path that can be used it
// is named after the document. False if there is no copy, and then `otherwise` says what that means.
bool prj_set_aside(spfx_project *project, spfx_id doc, const char *path, const void *text, size_t size,
                   const char *why, const char *otherwise);
bool prj_set_item_aside(spfx_project *project, const prj_draft_item *item, const char *why,
                        const char *otherwise);
// Copies a list that can't be read and says so with these words. False if there is no copy.
bool prj_set_list_aside(spfx_project *project, const tls_os_data *data, const char *path, const char *what);

prj_draft_item prj_draft_item_make(spfx_allocator a, spfx_id doc, const char *type, const char *path,
                                   const void *base, size_t base_size, const void *mine, size_t mine_size);

// OK if a list is still as it was when it was read or written here, NOT_FOUND if it is gone or another one is
// there, and else why that can't be told.
tls_os_status prj_draft_unchanged(const spfx_project *project, const prj_draft_named *list);

// Says once that something could not be kept at the last close, if the project folder says so.
void prj_draft_say_mark(const spfx_project *project);

#endif
