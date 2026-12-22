// Builds a macOS app: the player, the game's pack, Info.plist and an ad hoc signature. Everything is made in
// a folder beside the app's place and moved there at the end, so a failure leaves what was there before.
#include "document/store.h"
#include "export/codesign.h"
#include "export/licenses.h"
#include "export/macho.h"
#include "export/plist.h"
#include "os/os.h"

#include <spfx/tools/export.h>

#include <SDL3/SDL_filesystem.h>
#include <stdio.h>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#define MAX_PLAYER ((size_t)512 << 20)
#define MAX_PACK   ((size_t)2 << 30)
#define MAX_PLIST  ((size_t)1 << 20)
// Room left in a file name of 255 bytes for ".app" and the suffix of the folder it is built in.
#define MAX_NAME      200
#define PACK_PATH     "Resources/game.spfxpack"
#define LICENSES_PATH "Resources/Licenses.txt"

typedef struct builder {
  spfx_project *project;
  spfx_store *store;
  tls_os os;
  spfx_allocator allocator;
  bas_arena arena;
  const char *out_dir;
  const char *name, *file, *executable, *identifier; // file: the app's name; executable: the program's.
  const char *app, *partial;                         // Below out_dir.
} builder;

static bool fail(const builder *b, const char *code, const char *hint, const char *format, ...)
    SPFX_PRINTF(4, 5);
static bool fail(const builder *b, const char *code, const char *hint, const char *format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  doc_store_report(b->store, SPFX_ERROR, code, (spfx_at){0}, hint, "%s", message);
  return false;
}

static bool fail_write(const builder *b, const char *path, tls_os_status status) {
  // Every path below the output folder is fixed but for the game's name.
  const char *hint = status == TLS_OS_BAD_PATH
                         ? "The disk refuses the file name made from the game's name. Give the game a plainer "
                           "name in project.toml, then export again."
                         : "Check the folder's permissions and the space left on the disk.";
  return fail(b, "export.write", hint, "%s/%s can't be written: %s.", b->out_dir, path, tls_os_explain(status));
}

// ---- What the project says ----

// The name as a file name on every system: an app exported on one is often copied through another.
static const char *file_name_for(builder *b, const char *name) {
  size_t length = strlen(name), at = 0, used = 0;
  char *out = bas_arena_alloc(&b->arena, MAX_NAME + 8);
  uint32_t c;
  while ((c = bas_utf8_next((spfx_str){name, length}, &at)) != 0) {
    // Control characters and code points that are no characters can come along when a name is pasted.
    if (c < 0x20 || (c >= 0x7f && c <= 0x9f) || (c >= 0xfdd0 && c <= 0xfdef) || (c & 0xfffe) == 0xfffe)
      continue;
    if (c == '"') c = '\'';
    if (c == '<') c = '(';
    if (c == '>') c = ')';
    if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '|') c = '-';
    if (!used && (c == ' ' || c == '.')) continue;
    char bytes[4];
    int size = bas_utf8_encode(c, bytes);
    if (used + (size_t)size > MAX_NAME) break;
    memcpy(out + used, bytes, (size_t)size);
    used += (size_t)size;
  }
  while (used && (out[used - 1] == ' ' || out[used - 1] == '.')) used--;
  out[used] = 0;
  if (!used) return "Game";
  // Windows keeps a few names, such as CON, for devices.
  char normal[TLS_PATH_MAX + 1];
  if (tls_path_normalise(bas_str(out), normal)) return bas_arena_printf(&b->arena, "Game %s", out);
  return out;
}

// macOS reads the program's name out of Info.plist with accented letters taken apart. That is then not the
// name of the file the signature sealed, and the app fails verification. The app keeps the whole name.
static const char *program_name(const char *file) {
  for (const char *c = file; *c; c++)
    if ((unsigned char)*c >= 0x80) return "game";
  return file;
}

static const char *setting(builder *b, spfx_id settings, const char *key) {
  char value[512];
  if (!spfx_doc_get_string(b->store, (spfx_at){settings, {0}}, key, value, sizeof(value))) return NULL;
  return bas_arena_strdup(&b->arena, bas_str(value));
}

static bool read_settings(builder *b) {
  spfx_id settings = spfx_project_find(b->project, "project.toml");
  if (!settings.value) return fail(b, "export.settings", NULL, "project.toml can't be read.");
  b->name = setting(b, settings, "name");
  if (!b->name || !*b->name)
    return fail(b, "export.settings", "Add a line such as: name = \"My Game\"",
                "project.toml gives the game no name.");
  b->file = file_name_for(b, b->name);
  b->executable = program_name(b->file);
  b->identifier = setting(b, settings, "export.macos.bundle_id");
  if (!b->identifier) {
    // Stable for this project and unlike any other's, which is what macOS needs to tell apps apart.
    char id[SPFX_ID_TEXT_SIZE];
    spfx_id_format(settings, id);
    b->identifier = bas_arena_printf(&b->arena, "spfxd.game.%s", id);
  }
  if (!exp_plist_identifier_valid(b->identifier)) {
    return fail(
        b, "export.identifier", "Use letters, digits, dots and hyphens, such as \"com.example.mygame\".",
        "export.macos.bundle_id in project.toml, \"%s\", can't be an app's identifier.", b->identifier);
  }
  return true;
}

// ---- Files ----

// With no player named, the one beside spfx is taken. It is a macOS program only where spfx was built on a
// Mac, so anything else is told what to fetch and how to name it.
static bool read_player(builder *b, const char *player, tls_os_data *out) {
  const char *path = player;
  if (!path) {
    const char *beside = SDL_GetBasePath();
    path = bas_arena_printf(&b->arena, "%splayer", beside ? beside : "");
  }
  const char *name = path;
  for (const char *c = path; *c; c++) {
#ifdef _WIN32
    if (*c == '\\') name = c + 1;
#endif
    if (*c == '/') name = c + 1;
  }
  const char *folder =
      name == path ? "." : bas_arena_strdup(&b->arena, (spfx_str){path, (size_t)(name - path)});
  tls_os_status status = b->os.read_file(b->os.user, folder, name, MAX_PLAYER, b->allocator, out);
  if (player) {
    return status == TLS_OS_OK || fail(b, "export.player", "Give the macOS player with player=<file>.",
                                       "The player %s can't be read: %s.", path, tls_os_explain(status));
  }
  const char *needed = "Build the player on a Mac, then name it with player=<file>.";
  if (status != TLS_OS_OK) {
    return fail(b, "export.player", needed, "There is no macOS player beside spfx: %s can't be read: %s.",
                path, tls_os_explain(status));
  }
  return exp_macho_is((spfx_bytes){out->bytes, out->size}) ||
         fail(b, "export.player", needed, "There is no macOS player beside spfx: %s isn't a macOS program.",
              path);
}

static bool put_file(builder *b, const char *folder, const char *path, const void *data, size_t size) {
  const char *whole = bas_arena_printf(&b->arena, "%s/Contents/%s", folder, path);
  tls_os_status status = b->os.write_file(b->os.user, b->out_dir, whole, data, size);
  return status == TLS_OS_OK || fail_write(b, whole, status);
}

// Windows has no such mark, so an app exported there needs it set on the Mac it is copied to.
static bool make_executable(builder *b, const char *path) {
#ifdef _WIN32
  (void)b, (void)path;
  return true;
#else
  const char *whole = bas_arena_printf(&b->arena, "%s/%s", b->out_dir, path);
  int file = open(whole, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  bool done = file >= 0 && fchmod(file, 0755) == 0;
  if (file >= 0) close(file);
  return done || fail(b, "export.write", "Export to a disk that keeps file permissions.",
                      "%s can't be marked as a program.", whole);
#endif
}

// Removes a folder below out_dir with everything in it. Links are removed, never followed.
static bool remove_tree(builder *b, const char *path) {
  tls_os_list list;
  tls_os_status status = b->os.list(b->os.user, b->out_dir, path, NULL, b->allocator, &list);
  if (status != TLS_OS_OK) return status == TLS_OS_NOT_FOUND;
  bool done = true;
  // Sorted, so going backwards empties a folder before it is removed.
  for (int i = list.count - 1; i >= 0; i--)
    done = b->os.remove_path(b->os.user, b->out_dir, list.items[i].path) == TLS_OS_OK && done;
  tls_os_list_free(&list);
  return b->os.remove_path(b->os.user, b->out_dir, path) == TLS_OS_OK && done;
}

static void discard(builder *b, const char *path) {
  if (remove_tree(b, path)) return;
  doc_store_report(b->store, SPFX_WARNING, "export.left-behind", (spfx_at){0}, "Delete it by hand.",
                   "The folder %s/%s could not be removed.", b->out_dir, path);
}

// ---- Building ----

static bool sign_and_write(builder *b, const tls_os_data *player, const tls_os_data *pack) {
  const char *plist = exp_plist_write(
      &b->arena, &(exp_plist){.name = b->name, .executable = b->executable, .identifier = b->identifier});
  // The player in the app is made of other people's work too, and their licences go with every copy.
  const exp_sign_file files[] = {
      {.path = SPFX_STR(PACK_PATH), .data = {pack->bytes, pack->size}},
      {.path = SPFX_STR(LICENSES_PATH), .data = {exp_licenses_runtime, exp_licenses_runtime_size}},
  };
  exp_sign_desc desc = {.identifier = b->identifier,
                        .executable = {player->bytes, player->size},
                        .info_plist = {(const uint8_t *)plist, strlen(plist)},
                        .files = files,
                        .file_count = BAS_COUNT(files),
                        .allocator = b->allocator,
                        .diag = b->store->context.diag};
  exp_sign_result signature;
  if (!exp_codesign_adhoc(&desc, &signature)) return false;
  const char *program = bas_arena_printf(&b->arena, "MacOS/%s", b->executable);
  bool done = put_file(b, b->partial, "Info.plist", plist, strlen(plist)) &&
              put_file(b, b->partial, LICENSES_PATH, exp_licenses_runtime, exp_licenses_runtime_size) &&
              put_file(b, b->partial, program, signature.executable, signature.executable_size) &&
              make_executable(b, bas_arena_printf(&b->arena, "%s/Contents/%s", b->partial, program)) &&
              put_file(b, b->partial, "_CodeSignature/CodeResources", signature.code_resources,
                       signature.code_resources_size);
  exp_sign_result_free(&desc, &signature);
  return done;
}

static bool build(builder *b, const char *player_path) {
  const char *folders[] = {"Contents/MacOS", "Contents/Resources", "Contents/_CodeSignature"};
  for (int i = 0; i < BAS_COUNT(folders); i++) {
    const char *folder = bas_arena_printf(&b->arena, "%s/%s", b->partial, folders[i]);
    tls_os_status status = b->os.make_folders(b->os.user, b->out_dir, folder);
    if (status != TLS_OS_OK) return fail_write(b, folder, status);
  }
  const char *pack_path = bas_arena_printf(&b->arena, "%s/Contents/" PACK_PATH, b->partial);
  const char *whole = bas_arena_printf(&b->arena, "%s/%s", b->out_dir, pack_path);
  if (!spfx_project_pack(b->project, &(spfx_cook_target){.release = true}, whole)) return false;

  tls_os_data player = {0}, pack = {0};
  bool done = read_player(b, player_path, &player);
  if (done) {
    tls_os_status status = b->os.read_file(b->os.user, b->out_dir, pack_path, MAX_PACK, b->allocator, &pack);
    done = status == TLS_OS_OK
               ? sign_and_write(b, &player, &pack)
               : fail(b, "export.pack", NULL, "The new pack can't be read: %s.", tls_os_explain(status));
  }
  tls_os_data_free(b->allocator, &player);
  tls_os_data_free(b->allocator, &pack);
  return done;
}

// ---- Publishing ----

// Whether what stands where the app goes may be replaced: nothing, or an earlier export of this game.
static bool may_replace(builder *b, bool *exists) {
  *exists = false;
  tls_os_info info;
  tls_os_status status = b->os.info(b->os.user, b->out_dir, b->app, &info);
  if (status == TLS_OS_NOT_FOUND) return true;
  if (status != TLS_OS_OK) return fail_write(b, b->app, status);
  *exists = true;
  if (info.kind == TLS_KIND_FOLDER) {
    const char *path = bas_arena_printf(&b->arena, "%s/Contents/Info.plist", b->app);
    tls_os_data plist;
    status = b->os.read_file(b->os.user, b->out_dir, path, MAX_PLIST, b->allocator, &plist);
    bool same = status == TLS_OS_OK && exp_plist_names((const char *)plist.bytes, b->identifier);
    tls_os_data_free(b->allocator, &plist);
    if (same) return true;
  }
  return fail(b, "export.in-the-way", "Move it away, or export into another folder.",
              "%s/%s is there already and isn't an earlier export of this game.", b->out_dir, b->app);
}

static bool move(builder *b, const char *from, const char *to) {
  tls_os_status status = b->os.rename_file(b->os.user, b->out_dir, from, to);
  return status == TLS_OS_OK ||
         fail(b, "export.write", "Quit the game if it is running, then export again.",
              "%s/%s can't be moved into place: %s.", b->out_dir, from, tls_os_explain(status));
}

// How the entry that stands where the app goes is spelled: a disk that ignores letter case finds "my game.app"
// under "My Game.app".
typedef struct spelling {
  builder *builder;
  const char *found; // An entry that differs from the app's name in letter case only.
  bool exact;
} spelling;

static SDL_EnumerationResult SDLCALL match_spelling(void *user, const char *folder, const char *name) {
  (void)folder;
  spelling *s = user;
  if (strcmp(name, s->builder->app) == 0)
    s->exact = true;
  else if (tls_path_compare_folded(name, s->builder->app) == 0)
    s->found = bas_arena_strdup(&s->builder->arena, bas_str(name));
  return SDL_ENUM_CONTINUE;
}

// Replacing an app keeps the spelling of its entry, so an earlier export under another one is renamed first.
static bool respell(builder *b) {
  spelling s = {.builder = b};
  // A folder that can't be listed leaves the old spelling, which is no reason to fail the export.
  if (!SDL_EnumerateDirectory(b->out_dir, match_spelling, &s) || s.exact || !s.found) return true;
  return move(b, s.found, b->app);
}

static bool publish(builder *b, const char *suffix) {
  bool exists;
  if (!may_replace(b, &exists)) return false;
  if (!exists) return move(b, b->partial, b->app);
  if (!respell(b)) return false;
#ifdef __APPLE__
  // Exchanging the two leaves no moment without an app. Some disks can't; they get the two moves below.
  const char *from = bas_arena_printf(&b->arena, "%s/%s", b->out_dir, b->partial);
  const char *to = bas_arena_printf(&b->arena, "%s/%s", b->out_dir, b->app);
  if (renamex_np(from, to, RENAME_SWAP) == 0) {
    discard(b, b->partial); // It holds the earlier export now.
    return true;
  }
#endif
  const char *aside = bas_arena_printf(&b->arena, "%s.old-%s", b->app, suffix);
  if (!move(b, b->app, aside)) return false;
  if (!move(b, b->partial, b->app)) {
    move(b, aside, b->app);
    return false;
  }
  discard(b, aside);
  return true;
}

static bool export_app(builder *b, const spfx_export_desc *desc) {
  size_t errors = spfx_project_check(b->project);
  if (errors) {
    return fail(b, "export.check", "Each problem is listed above with what to do about it.",
                errors == 1 ? "The project has %zu problem, so it wasn't exported."
                            : "The project has %zu problems, so it wasn't exported.",
                errors);
  }
  if (!read_settings(b)) return false;
  tls_os_status status = b->os.make_folders(b->os.user, b->out_dir, "");
  if (status != TLS_OS_OK) {
    return fail(b, "export.write", "Choose a folder you can write to.", "%s can't be used: %s.", b->out_dir,
                tls_os_explain(status));
  }
  uint64_t random;
  if (b->os.random_u64(b->os.user, &random) != TLS_OS_OK)
    return fail(b, "export.write", NULL, "The operating system gave no random number.");
  const char *suffix = bas_arena_printf(&b->arena, "%08x", (unsigned)random);
  b->app = bas_arena_printf(&b->arena, "%s.app", b->file);
  b->partial = bas_arena_printf(&b->arena, "%s.partial-%s", b->app, suffix);
  // Asked again before publishing, but there is no point in cooking a game that has nowhere to go.
  bool exists;
  if (!may_replace(b, &exists)) return false;
  if (build(b, desc->player) && publish(b, suffix)) return true;
  discard(b, b->partial);
  return false;
}

bool spfx_export_macos(spfx_project *project, const spfx_export_desc *desc) {
  if (!project || !desc) return false;
  builder b = {.project = project, .store = spfx_project_store(project), .os = tls_os_system()};
  b.allocator = b.store->context.allocator;
  if (!desc->out_dir || !*desc->out_dir)
    return fail(&b, "export.write", NULL, "No folder was given to export into.");
  b.out_dir = desc->out_dir;
  bas_arena_init(&b.arena, b.allocator, 4096);
  bool done = export_app(&b, desc);
  bas_arena_free(&b.arena);
  return done;
}
