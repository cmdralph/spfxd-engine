// spfx_project_check keeps what it learned of each file. That never changes its answer.
#include "fixture.h"

#define HEAD(type, id) "spfx = \"" type " 1\"\nid = \"" id "\"\n"

static int reads; // Of files of the project.
static tls_os real;

static tls_os_status counted_read(void *user, const char *root, const char *path, size_t max,
                                  spfx_allocator a, tls_os_data *out) {
  tls_os_status status = real.read_file(user, root, path, max, a, out);
  reads += status == TLS_OS_OK;
  return status;
}

TEST(check_reads_only_what_changed) {
  fixture f;
  fixture_new(&f, "check-reads");
  put(&f, "scripts/a.luau", "-- spfx:id 1f5kznwj47ta\nreturn {}\n");
  put(&f, "scripts/b.luau", "return {}\n");
  put(&f, "art/a.png", "abc");
  put(&f, "materials/red.material.toml", HEAD("material", "3f5kznwj47ta"));
  real = f.os;
  f.os.read_file = counted_read;
  fixture_open(&f);
  CHECK_INT(spfx_project_check(f.project), 0);
  reads = 0;
  CHECK_INT(spfx_project_check(f.project), 0);
  CHECK_INT(reads, 0);
  // One outside change, seen or not, is one file read again.
  put(&f, "materials/red.material.toml", HEAD("material", "3f5kznwj47ta") "roughness = 0.25\n");
  CHECK_INT(spfx_project_check(f.project), 0);
  CHECK(reads >= 1 && reads <= 2);
  fixture_end(&f);
}

// Everything a check says, in order.
typedef struct answer {
  size_t errors;
  size_t used;
  char text[65536];
} answer;

static answer *into;

static void record(void *user, const spfx_diag *d) {
  (void)user;
  if (!into) return;
  char asset[SPFX_ID_TEXT_SIZE], object[SPFX_ID_TEXT_SIZE];
  spfx_id_format(d->asset, asset);
  spfx_id_format(d->object, object);
  int wrote = snprintf(into->text + into->used, sizeof(into->text) - into->used, "%d %s %s:%d %s %s %s|%s\n",
                       (int)d->severity, d->code, d->path ? d->path : "", d->line, asset, object, d->message,
                       d->hint ? d->hint : "");
  into->used = BAS_MIN(into->used + (size_t)(wrote > 0 ? wrote : 0), sizeof(into->text) - 1);
}

static void ask(spfx_project *project, answer *out) {
  out->used = 0;
  out->text[0] = 0;
  into = out;
  out->errors = spfx_project_check(project);
  into = NULL;
}

static uint64_t random_state = 0x2545f4914f6cdd1d;

static unsigned pick(unsigned count) {
  random_state ^= random_state << 13;
  random_state ^= random_state >> 7;
  random_state ^= random_state << 17;
  return (unsigned)(random_state % count);
}

enum { SLOTS = 6, IDS = 8 };

static const char *const ids[IDS] = {"1a000000000a", "1b000000000b", "1c000000000c", "1d000000000d",
                                     "1e000000000e", "1f000000000f", "1g000000000g", SCENE_ID};

static void slot_path(unsigned slot, char out[64]) {
  static const char *const paths[SLOTS] = {
      "scenes/a.scene.toml", "scenes/b.scene.toml", "materials/m.material.toml",
      "scripts/s.luau",      "art/i.png",           "art/i.png.meta.toml"};
  snprintf(out, 64, "%s", paths[slot]);
}

// Good and damaged texts, with references to files and objects that are there or not.
static void file_text(unsigned slot, char out[1024]) {
  const char *id = ids[pick(IDS)], *other = ids[pick(IDS)], *object = ids[pick(IDS)];
  if (slot == 3) {
    snprintf(out, 1024, "-- spfx:id %s\nreturn \"@%s\"\n", id, other);
    return;
  }
  if (slot == 4) {
    snprintf(out, 1024, "png %u", pick(3));
    return;
  }
  const char *type = slot < 2 ? "scene" : slot == 2 ? "material" : "asset";
  int used = snprintf(out, 1024, "spfx = \"%s 1\"\nid = \"%s\"\n", type, id);
  switch (pick(7)) {
  case 0: break;
  case 1: snprintf(out + used, 1024 - (size_t)used, "base_color_map = \"@%s art/i.png\"\n", other); break;
  case 2:
    snprintf(out + used, 1024 - (size_t)used,
             "\n[entity.%s]\nname = \"E\"\nsprite.image = \"@%s#%s scenes/a.scene.toml\"\n", object, other,
             ids[pick(IDS)]);
    break;
  case 3: snprintf(out + used, 1024 - (size_t)used, "\n[entity.%s]\nname = \"E\"\n", object); break;
  case 4: snprintf(out + used, 1024 - (size_t)used, "speed = = 1\n"); break;
  case 5:
    snprintf(out + used, 1024 - (size_t)used, "\n[entity.%s]\nlight.range = \"far\"\nparent = \"%s\"\n",
             object, ids[pick(IDS)]);
    break;
  default: snprintf(out, 1024, "title = \"not ours\"\n"); break;
  }
}

static spfx_id random_document(spfx_store *store) {
  spfx_id open[64];
  size_t count = spfx_store_documents(store, open, 64);
  return count ? open[pick((unsigned)BAS_MIN(count, 64))] : (spfx_id){0};
}

static void change(fixture *f) {
  spfx_store *store = spfx_project_store(f->project);
  unsigned slot = pick(SLOTS);
  char path[64], text[1024], to[64];
  slot_path(slot, path);
  spfx_id doc = random_document(store);
  switch (pick(10)) {
  case 0:
    file_text(slot, text);
    put(f, path, text);
    look_again(f);
    break;
  case 1: // Seen only by the check itself.
    file_text(slot, text);
    put(f, path, text);
    break;
  case 2:
    if (there(f, path)) drop(f, path);
    if (pick(2)) look_again(f);
    break;
  case 3:
    slot_path((slot + 1) % SLOTS, to);
    if (there(f, path) && !there(f, to)) move(f, path, to);
    look_again(f);
    break;
  case 4: spfx_project_find(f->project, path); break;
  case 5: {
    char value[64];
    snprintf(value, sizeof(value), "\"@%s\"", ids[pick(IDS)]);
    spfx_at root = {doc, {0}};
    if (doc.value) spfx_doc_set(store, root, pick(2) ? "base_color_map" : "start_scene", value);
    break;
  }
  case 6: {
    spfx_at added = spfx_doc_add(store, (spfx_at){doc, {0}}, "entity", (spfx_id){0});
    if (!added.object.value) break;
    char value[64];
    snprintf(value, sizeof(value), "\"@%s#%s\"", ids[pick(IDS)], ids[pick(IDS)]);
    spfx_doc_set(store, added, "sprite.image", value);
    break;
  }
  case 7: {
    spfx_id children[32];
    size_t count = spfx_doc_children(store, (spfx_at){doc, {0}}, children, 32);
    if (count) spfx_doc_remove(store, (spfx_at){doc, children[pick((unsigned)BAS_MIN(count, 32))]});
    break;
  }
  case 8:
    if (pick(2))
      spfx_doc_undo(store, (spfx_id){0});
    else
      spfx_doc_redo(store, (spfx_id){0});
    break;
  default:
    if (pick(3))
      spfx_project_update(f->project);
    else
      spfx_project_save(f->project);
    break;
  }
}

TEST(check_answers_as_a_fresh_check_would_after_any_change) {
  static answer first, kept, fresh;
  fixture f;
  fixture_new(&f, "check-random");
  fixture_open(&f);
  // The project's messages go where the test can read them whole.
  f.project->outer_diag = (spfx_diag_sink){record, NULL};
  int failures = 0;
  for (int step = 0; step < 800 && failures < 3; step++) {
    change(&f);
    // The first check after a change may say what is only said once; the second keeps all it says.
    ask(f.project, &first);
    ask(f.project, &kept);
    prj_check_forget_all(f.project);
    ask(f.project, &fresh);
    if (first.errors != fresh.errors || kept.errors != fresh.errors || strcmp(kept.text, fresh.text) != 0) {
      failures++;
      test_fail(__FILE__, __LINE__, "step %d: %zu errors kept, %zu fresh\n--kept\n%s--fresh\n%s", step,
                kept.errors, fresh.errors, kept.text, fresh.text);
    }
  }
  f.project->outer_diag = fixture_sink(&f);
  fixture_end(&f);
}
