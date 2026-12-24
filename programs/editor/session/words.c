// Commands typed as text, event sheets as sentences, and handing files to other programs.
#include "internal.h"

#include <stdlib.h>

// ---- Commands ----

spfx_commands *ses_commands(ses_session *ses) {
  return ses->commands;
}

bool ses_run(ses_session *ses, const char *line, void (*print)(void *user, const char *line), void *user) {
  if (!line) return false;
  ses_settle(ses);
  while (*line == ' ') line++;
  const spfx_command *command =
      spfx_commands_find(ses->commands, ses_text(ses->frame, "%.*s", (int)strcspn(line, " "), line));
  if (command && command->flags & SPFX_COMMAND_EDITS && ses_playing(ses)) {
    ses_say(ses, SPFX_ERROR, "editor.playing", "Stop the game first.",
            "\"%s\" changes the project, and that isn't possible while playing.", command->title);
    return false;
  }
  size_t count, named = 0;
  ses_item *items = ses_chosen(ses, &count);
  spfx_id *selection = ses_arena_alloc(ses->frame, count * sizeof(*selection));
  for (size_t i = 0; i < count; i++)
    if (items[i].id.value) selection[named++] = items[i].id;
  // Without an open scene, undo and redo get one that no step touched: zero would mean every document.
  bool history = command && (!strcmp(command->name, "undo") || !strcmp(command->name, "redo"));
  spfx_id focus = history && !ses->scene.value ? (spfx_id){UINT64_MAX} : ses->scene;
  bool good = spfx_command_run(ses->commands,
                               &(spfx_command_context){.project = ses->project,
                                                       .focus = focus,
                                                       .selection = selection,
                                                       .selection_count = named,
                                                       .print = print,
                                                       .print_user = user},
                               line);
  ses_problems_locate(ses); // A command may have checked the project again.
  ses_selection_update(ses);
  return good;
}

// ---- Event sheets ----

typedef struct sheet_walk {
  ses_session *ses;
  spfx_id sheet;
  ses_sheet_line *out;
  size_t max, count;
  int rows;
} sheet_walk;

static void add_line(sheet_walk *w, spfx_id object, ses_sheet_part part, int row) {
  ses_session *ses = w->ses;
  if (w->count < w->max) {
    spfx_at at = {w->sheet, object};
    size_t length = spfx_sheet_sentence(ses->env, ses->store, at, NULL, 0);
    char *text = ses_arena_alloc(ses->frame, length + 1);
    spfx_sheet_sentence(ses->env, ses->store, at, text, length + 1);
    int problems = 0;
    for (size_t i = 0; i < ses->problems.count; i++) {
      const ses_known *p = &ses->problems.items[i];
      if (p->severity == SPFX_NOTE || p->file.value != w->sheet.value) continue;
      // Some know the very block, others only the number of the row.
      problems += p->object.value ? p->object.value == object.value : part == SES_SHEET_ROW && p->line == row;
    }
    w->out[w->count] = (ses_sheet_line){at, part, row, text, problems};
  }
  w->count++;
}

static void add_lines(sheet_walk *w, spfx_id parent, int row) {
  spfx_store *store = w->ses->store;
  spfx_at at = {w->sheet, parent};
  size_t count = spfx_doc_children(store, at, NULL, 0);
  spfx_id *ids = ses_arena_alloc(w->ses->frame, count * sizeof(*ids));
  spfx_doc_children(store, at, ids, count);
  // What must be true comes before what then happens, whatever the order in the file.
  static const char *const kinds[] = {"if", "do", "row"};
  for (int k = 0; k < 3; k++)
    for (size_t i = 0; i < count; i++) {
      const char *kind = spfx_doc_kind(store, (spfx_at){w->sheet, ids[i]});
      if (!kind || strcmp(kind, kinds[k]) != 0) continue;
      if (k < 2) {
        add_line(w, ids[i], k ? SES_SHEET_ACTION : SES_SHEET_CONDITION, row);
        continue;
      }
      int number = ++w->rows;
      add_line(w, ids[i], SES_SHEET_ROW, number);
      add_lines(w, ids[i], number);
    }
}

size_t ses_sheet(ses_session *ses, spfx_id sheet, ses_sheet_line *out, size_t max) {
  spfx_asset_info info;
  if (!spfx_project_asset(ses->project, sheet, &info) || info.missing || strcmp(info.type, "sheet") != 0 ||
      !spfx_project_find(ses->project, info.path).value)
    return 0;
  sheet_walk walk = {.ses = ses, .sheet = sheet, .out = out, .max = max};
  add_lines(&walk, (spfx_id){0}, 0);
  return walk.count;
}

// ---- Other programs ----

#define MOST_WORDS 32

// A word of SPFX_EDITOR with the path and the line in their places. Neither is looked at again, so a file may
// be called "{line}.luau".
static const char *fill_in(ses_session *ses, const char *word, const char *path, const char *line) {
  const char *out = "";
  while (*word) {
    bool file = !strncmp(word, "{file}", 6), number = !strncmp(word, "{line}", 6);
    if (file || number) {
      out = ses_text(ses->frame, "%s%s", out, file ? path : line);
      word += 6;
      continue;
    }
    size_t plain = 1 + strcspn(word + 1, "{");
    out = ses_text(ses->frame, "%s%.*s", out, (int)plain, word);
    word += plain;
  }
  return out;
}

// Inside quotes cmd.exe leaves everything alone but variables, the quote itself and the end of a line. A file
// in a project may be named by anyone, so a word with one of these is not handed to it.
bool ses_batch_can_take(const char *word) {
  for (; *word; word++)
    if (*word == '%' || *word == '!' || *word == '"' || (unsigned char)*word < 32) return false;
  return true;
}

bool ses_open_outside(ses_session *ses, spfx_id file, int line) {
  spfx_asset_info info;
  // Only text that a person writes. Anything else in a project might be a program.
  if (!spfx_project_asset(ses->project, file, &info) || info.missing ||
      (strcmp(info.type, "script") != 0 && strcmp(info.type, "sheet") != 0))
    return false;
  const char *path = ses_text(ses->frame, "%s/%s", ses->root, info.path);
  const char *number = ses_text(ses->frame, "%d", line > 0 ? line : 1);
  const char *wanted = ses_wanted_editor(ses);
  bool good;
  if (wanted && wanted[strspn(wanted, " ")]) {
    const char *words[MOST_WORDS + 2] = {0};
    size_t count = 0;
    for (char *at = ses_text(ses->frame, "%s", wanted); count < MOST_WORDS;) {
      at += strspn(at, " ");
      if (!*at) break;
      const char *end = *at == '"' ? "\"" : " ";
      at += *at == '"';
      char *word = at;
      at += strcspn(at, end);
      if (*at) *at++ = 0;
      words[count++] = fill_in(ses, word, path, number);
    }
    if (!strstr(wanted, "{file}")) words[count++] = path;
    good = ses_start_program(words);
  } else {
    good = ses_open_with_system(path);
  }
  if (!good)
    ses_say(ses, SPFX_WARNING, "editor.outside", "Name your editor in the environment variable SPFX_EDITOR.",
            "No program could be started to show %s.", info.path);
  return good;
}
