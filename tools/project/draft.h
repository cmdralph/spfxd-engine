// What the files of kept unsaved edits share. draft.c has the claim and what waits, draft_back.c puts one
// document back, draft_keep.c writes the lists, draft_find.c finds them and draft_file.c has their bytes.
#ifndef PRJ_DRAFT_H
#define PRJ_DRAFT_H

#include "project/project.h"

#define PRJ_NO_COPY "No copy could be made either: make sure the project folder can be written to."
#define PRJ_THEY_STAY                                                                                        \
  "No copy could be made in " PRJ_BACKUP_FOLDER                                                              \
  " either, so they stay in your user folder, and every start "                                              \
  "tries again."
#define PRJ_UNWRITTEN "can't be written to your user folder"

// A list in the user folder.
typedef struct prj_draft_list {
  char path[PRJ_USER_NAME];
  uint64_t number; // Its own, by which other lists name it.
} prj_draft_list;

// Kept on a project that keeps its unsaved edits.
typedef struct prj_draft_state {
  char *root;        // Of the project, for the lists. NULL if it can't be told.
  tls_os_lock *lock; // The claim. Everything about lists below is only known with it.
  char lock_name[PRJ_USER_NAME];
  uint64_t tried_ns;             // When the claim was last tried.
  const char *unclaimed;         // Why there is none, to end "Your unsaved changes to X".
  bool elsewhere;                // Another window has it.
  bool said_taken, said_failing; // That, and that it can't be had.
  bool said_unread;              // That a list can't be read.

  // Lists that were dealt with. Each new one names all of them, so that none is looked at again.
  prj_draft_list list;                // The newest of this folder. Without a path if there is none.
  BAS_ARRAY(prj_draft_list) old;      // Others of this folder, which are to go.
  BAS_ARRAY(prj_draft_list) borrowed; // Those of other folders, which stay.
  uint32_t turn;                      // The highest of any.
  bool over;                          // `list` keeps nothing and names all there are.

  prj_draft_items held;      // Items that wait for their file or can't be copied. They go into every list.
  uint64_t waiting_seen;     // What the files looked like that they wait for, when they were last tried.
  uint64_t waiting_tried_ns; // When that was.
  bool waiting_unread;       // One waits for a file that is known but could not be read.

  bas_map saved;      // Documents whose edits were saved here.
  bas_map replaced;   // The texts that those saves replaced, by hash.
  bool opened;        // The open is over, so what comes back from now on is said.
  prj_draft *closing; // The last list, while it is put together. What is said goes into it.
  bool stale_said;    // That an old list can't be removed.
} prj_draft_state;

prj_draft_state *prj_draft_state_of(const spfx_project *project); // NULL if the project keeps nothing.

// ---- The claim (draft.c) ----

// Makes this window the one that looks after the unsaved edits, and takes over what was kept: into the open
// documents, or while closing only into the next list. True if it is that window already. False if another
// one is or if a list can't be read right now, which is said once.
bool prj_draft_claim(spfx_project *project);
// Copies the held items for whose documents there is something newer here, and those that could not be copied
// before. With `quiet` they are only marked.
void prj_draft_settle(spfx_project *project, bool quiet);

// ---- One document (draft_back.c) ----

// Puts a copy of an edited text where a person can find it, and says so. Without a path that can be used it
// is named after the document. False if there is no copy, and then `otherwise` says what that means; nothing
// is said if that is NULL.
bool prj_set_aside(spfx_project *project, spfx_id doc, const char *path, const void *text, size_t size,
                   const char *why, const char *otherwise);
bool prj_set_item_aside(spfx_project *project, const prj_draft_item *item, const char *why,
                        const char *otherwise);
prj_draft_item prj_draft_item_make(spfx_allocator a, spfx_id doc, const char *type, const char *path,
                                   const void *base, size_t base_size, const void *mine, size_t mine_size);
// Puts an item into its document, which has no unsaved edits, or else copies it or lets it wait. True if it
// is back.
bool prj_draft_put_back(spfx_project *project, prj_draft_item *item);
// Whether the project knows the file of an item but can't read it now, although it could when it was found.
bool prj_draft_unread(spfx_project *project, const prj_draft_item *item);
// Moves an item to those that go into every list.
void prj_draft_hold(spfx_project *project, prj_draft_item *item);

// ---- The files (draft_find.c) ----

typedef BAS_ARRAY(prj_draft) prj_drafts;
#define PRJ_DRAFT_WHERE (PRJ_DRAFT_ROOT_MAX + 1)
// Reads the lists that nobody has dealt with, in the order in which that is to be done, and notes in the
// state which files there are. Free each. Not OK if one that may be this folder's can't be read or judged
// now: nothing is dealt with then, and `where` is the file or folder that is in the way.
tls_os_status prj_draft_find(spfx_project *project, prj_drafts *out, char where[PRJ_DRAFT_WHERE]);
// The name of a new list with this turn, or of one apart if that is zero. False if there is no user folder.
bool prj_draft_name(const spfx_project *project, uint32_t turn, prj_draft_list *out);
// The absolute path of the project's folder, on Windows without following drive letters that stand for
// another path. NULL if that can't be had.
char *prj_draft_root(const spfx_project *project);

// Says once that something could not be kept at the last close, if the project folder says so.
void prj_draft_say_mark(const spfx_project *project);

#endif
