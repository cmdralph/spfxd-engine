// Errors and notes of scripts as diagnostics: where they happened, in plain words, each at most once a
// second.
#include "script/script.h"

#include <spfx/script_component.h>

#include <stdio.h>
#include <stdlib.h>

#define REPORT_EVERY_NS  ((uint64_t)1000000000)
#define REPORT_MAX_NOTES 8

_Noreturn void scr_raise(lua_State *L, const char *code, const char *hint, const char *format, ...) {
  scr_failure *failure = &scr_of(L)->failure;
  va_list args;
  va_start(args, format);
  vsnprintf(failure->message, sizeof(failure->message), format, args);
  va_end(args);
  failure->code = code;
  failure->hint = hint;
  lua_pushstring(L, failure->message);
  lua_error(L);
}

// How many bytes of a text fit in max without cutting a character in half.
static int fitting(const char *text, size_t max) {
  size_t len = strlen(text);
  if (len <= max) return (int)len;
  while (max && ((unsigned char)text[max] & 0xc0) == 0x80) max--;
  return (int)max;
}

// ---- Places ----

static bool made_of(const scr_code *code, const char *path, const void *env) {
  // Luau cuts long paths short.
  return code && !strncmp(code->blob.path, path, LUA_IDSIZE - 1) && (!env || code->env == env);
}

// The loaded version a function of this file belongs to. Without an environment the newest is assumed.
static const scr_code *find_code(const spfx_scripts *scripts, const char *path, const void *env) {
  if (made_of(scripts->loading, path, env)) return scripts->loading;
  for (int i = 0; i < scripts->modules.count; i++)
    for (const scr_code *code = scripts->modules.items[i]->code; code; code = code->next)
      if (made_of(code, path, env)) return code;
  return NULL;
}

static scr_site site_at(const spfx_scripts *scripts, const char *path, int line, const void *env) {
  scr_site site = {.path = path, .line = line, .label = ""};
  const scr_code *code = find_code(scripts, path, env);
  if (!code) return site;
  site.path = code->blob.path; // Stays valid when the frame is gone.
  site.asset = code->blob.info.script;
  if (!(code->blob.flags & SPFX_SCRIPT_IS_SHEET)) return site;
  site.line = 0; // The generated code has lines, the sheet has rows.
  if (line < 1 || (uint32_t)line > code->blob.line_count) return site;
  spfx_script_line from = scr_blob_line(&code->blob, (uint32_t)line - 1);
  site.object = from.block.value ? from.block : from.row;
  site.label = scr_blob_string(&code->blob, from.label);
  return site;
}

// The place a frame is at. False for frames that are not of a script.
static bool frame_site(const spfx_scripts *scripts, lua_State *L, int level, lua_Debug *ar, scr_site *out) {
  if (!lua_getinfo(L, level, "sln", ar) || ar->currentline <= 0) return false;
  const void *env = NULL;
  if (lua_checkstack(L, 2) && lua_getinfo(L, level, "f", ar)) {
    lua_getfenv(L, -1);
    env = lua_topointer(L, -1);
    lua_pop(L, 2);
  }
  *out = site_at(scripts, ar->short_src, ar->currentline, env);
  return true;
}

scr_site scr_site_here(spfx_scripts *scripts, lua_State *L) {
  lua_Debug ar;
  scr_site site = {.path = scripts->running.path, .label = ""};
  int depth = lua_stackdepth(L);
  for (int level = 0; level < depth; level++)
    if (frame_site(scripts, L, level, &ar, &site)) {
      if (!find_code(scripts, ar.short_src, NULL)) site.path = scripts->running.path;
      break;
    }
  return site;
}

// ---- Repeats ----

static void close_repeat(spfx_scripts *scripts, scr_repeat *r) {
  if (r->count) {
    spfx_diag diag = {.severity = r->severity,
                      .code = r->code,
                      .path = r->path[0] ? r->path : NULL,
                      .asset = r->asset,
                      .object = r->object,
                      .entity = r->entity,
                      .line = r->line};
    bas_report(scripts->diag, diag, "The same thing happened %u more time%s.", r->count,
               r->count == 1 ? "" : "s");
  }
  r->key = 0;
}

void scr_repeats_flush(spfx_scripts *scripts, bool all) {
  uint64_t now = scr_now_ns(scripts);
  for (int i = 0; i < BAS_COUNT(scripts->repeats); i++) {
    scr_repeat *r = &scripts->repeats[i];
    if (!r->key || (!all && now - r->since_ns < REPORT_EVERY_NS)) continue;
    bool goes_on = r->count && !all;
    uint64_t key = r->key;
    close_repeat(scripts, r);
    if (goes_on) r->key = key, r->since_ns = now, r->count = 0;
  }
}

// Delivers the first of its kind and counts the rest. Returns false if it was counted.
static bool deliver(spfx_scripts *scripts, const spfx_diag *diag, const char *message) {
  uint64_t parts[] = {bas_hash_str(bas_str(diag->path)), bas_hash_str(bas_str(diag->code)),
                      diag->object.value, (uint64_t)diag->line};
  uint64_t key = bas_hash(parts, sizeof(parts), 0) | 1;
  scr_repeat *slot = &scripts->repeats[0];
  for (int i = 0; i < BAS_COUNT(scripts->repeats); i++) {
    scr_repeat *r = &scripts->repeats[i];
    if (r->key == key) {
      r->count++;
      return false;
    }
    if (slot->key && (!r->key || r->since_ns < slot->since_ns)) slot = r;
  }
  if (slot->key) close_repeat(scripts, slot);
  *slot = (scr_repeat){.key = key,
                       .since_ns = scr_now_ns(scripts),
                       .severity = diag->severity,
                       .code = diag->code,
                       .asset = diag->asset,
                       .object = diag->object,
                       .entity = diag->entity,
                       .line = diag->line};
  snprintf(slot->path, sizeof(slot->path), "%s", diag->path ? diag->path : "");
  bas_report(scripts->diag, *diag, "%s", message);
  return true;
}

void scr_report(spfx_scripts *scripts, lua_State *L, spfx_severity severity, const char *code,
                const char *hint, const char *format, ...) {
  char message[1024];
  scr_site site = scr_site_here(scripts, L);
  int start =
      *site.label ? snprintf(message, sizeof(message), "%.*s: ", fitting(site.label, 400), site.label) : 0;
  va_list args;
  va_start(args, format);
  vsnprintf(message + start, sizeof(message) - (size_t)start, format, args);
  va_end(args);
  spfx_diag diag = {.severity = severity,
                    .code = code,
                    .hint = hint,
                    .path = site.path,
                    .asset = site.asset,
                    .object = site.object,
                    .entity = scripts->running.entity,
                    .line = site.line};
  deliver(scripts, &diag, message);
}

void scr_report_plain(spfx_scripts *scripts, spfx_diag diag, const char *format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  bas_report(scripts->diag, diag, "%s", message);
}

// ---- Errors ----

typedef struct report_error {
  char message[1024];
  const char *code, *hint;
  char path[LUA_IDSIZE]; // From in front of the message; empty if it had none.
  int line;
} report_error;

static const char *callback_name(scr_callback callback) {
  switch (callback) {
  case SCR_CALL_LOAD: return "the file itself";
  case SCR_CALL_START: return "`start`";
  case SCR_CALL_TICK: return "`tick`";
  case SCR_CALL_FRAME: return "`frame`";
  default: return "a sequence";
  }
}

// Luau writes "path:line: " in front of a message, once more for every time a script passes the error on. The
// last one is where it began.
static const char *strip_places(const char *text, report_error *out) {
  for (;;) {
    size_t at = strcspn(text, "\n:");
    for (int tries = 0; text[at] == ':' && !(text[at + 1] >= '0' && text[at + 1] <= '9') && tries < 4;
         tries++)
      at += 1 + strcspn(text + at + 1, "\n:");
    if (text[at] != ':' || at >= sizeof(out->path)) return text;
    char *end;
    long line = strtol(text + at + 1, &end, 10);
    if (end[0] != ':' || end[1] != ' ' || line < 1 || line > 1 << 24) return text;
    memcpy(out->path, text, at);
    out->path[at] = 0;
    out->line = (int)line;
    text = end + 2;
  }
}

static void describe_memory(spfx_scripts *scripts, lua_State *thread, report_error *out) {
  size_t held = 0;
  const char *name = NULL;
  if (scripts->heap.used < scripts->heap.limit / 2 && lua_stackdepth(thread) > 1000) {
    // Luau reports a stack that has grown too large as memory running out.
    out->code = scr_translate("stack overflow", out->message, sizeof(out->message), &out->hint);
    return;
  }
  for (int i = 0; i < scripts->modules.count; i++) {
    size_t bytes = lua_totalbytes(scripts->L, scripts->modules.items[i]->memory_category);
    if (bytes > held) held = bytes, name = scr_module_name(scripts->modules.items[i]);
  }
  out->code = "script.memory";
  out->hint = "Look for a table that only grows, or text put together in a loop.";
  double limit = (double)scripts->heap.limit / (1 << 20);
  if (name)
    snprintf(out->message, sizeof(out->message),
             "Scripts have used up their %.0f MB of memory. \"%s\" holds the most, %.1f MB.", limit, name,
             (double)held / (1 << 20));
  else
    snprintf(out->message, sizeof(out->message), "Scripts have used up their %.0f MB of memory.", limit);
}

void scr_raise_memory(lua_State *L) {
  report_error error = {0};
  describe_memory(scr_of(L), L, &error);
  scr_raise(L, error.code, error.hint, "%s", error.message);
}

static void describe_trip(const spfx_scripts *scripts, const scr_running *who, report_error *out) {
  out->code = "script.too-long";
  out->hint = who->module ? "Look for a loop that never ends. Save the file to start the script again."
                          : "Look for a loop that never ends.";
  char limit[48];
  if (scripts->limits.tripped == SCR_TRIP_STEPS)
    snprintf(limit, sizeof(limit), "%u steps", scripts->step_limit);
  else
    snprintf(limit, sizeof(limit), "%u ms", scripts->time_limit_ms);
  snprintf(out->message, sizeof(out->message),
           "This was still running after %s in %s, so the script was stopped.", limit,
           callback_name(who->callback));
}

static void describe(spfx_scripts *scripts, lua_State *thread, const scr_running *who, report_error *out) {
  *out = (report_error){.code = "script.error"};
  if (scripts->limits.tripped) {
    describe_trip(scripts, who, out);
    return;
  }
  if (lua_status(thread) == LUA_YIELD) {
    out->code = "script.yield";
    out->hint = "Use `wait` or `wait_until` in a sequence.";
    snprintf(out->message, sizeof(out->message),
             "`coroutine.yield` was used outside a coroutine of the script, so this will not go on.");
    return;
  }
  int type = lua_gettop(thread) ? lua_type(thread, -1) : LUA_TNIL;
  if (type != LUA_TSTRING) {
    snprintf(out->message, sizeof(out->message), "The script stopped with an error that has no message.");
    out->hint = "Give `error` a text.";
    return;
  }
  const char *text = strip_places(lua_tolstring(thread, -1, NULL), out);
  if (!strcmp(text, "not enough memory")) {
    describe_memory(scripts, thread, out);
  } else if (!strcmp(text, scripts->failure.message) && scripts->failure.code) {
    snprintf(out->message, sizeof(out->message), "%s", text);
    out->code = scripts->failure.code;
    out->hint = scripts->failure.hint;
  } else {
    out->code = scr_translate(text, out->message, sizeof(out->message), &out->hint);
  }
}

static void add_notes(spfx_scripts *scripts, lua_State *thread, int level, const spfx_diag *of) {
  int depth = lua_stackdepth(thread), notes = 0, more = 0;
  for (; level < depth; level++) {
    lua_Debug ar;
    scr_site site;
    if (!frame_site(scripts, thread, level, &ar, &site)) continue;
    if (notes++ >= REPORT_MAX_NOTES) {
      more++;
      continue;
    }
    spfx_diag note = {.severity = SPFX_NOTE,
                      .code = of->code,
                      .path = site.path,
                      .asset = site.asset,
                      .object = site.object,
                      .entity = of->entity,
                      .line = site.line};
    const char *place = *site.label ? site.label : ar.name && *ar.name ? ar.name : "the file itself";
    bas_report(scripts->diag, note, "Called from %s.", place);
  }
  if (more) {
    spfx_diag note = {.severity = SPFX_NOTE, .code = of->code, .path = of->path, .entity = of->entity};
    bas_report(scripts->diag, note, "Called from %d more place%s.", more, more == 1 ? "" : "s");
  }
}

static void stop_module(spfx_scripts *scripts, const scr_running *who, const spfx_diag *diag,
                        const char *message) {
  if (!who->module || who->module->stopped) return;
  who->module->stopped = true;
  spfx_script_error event = {.entity = who->entity,
                             .source = {who->module->script},
                             .line = diag->line > 0 ? (uint32_t)diag->line : 0};
  memcpy(event.message, message, (size_t)fitting(message, sizeof(event.message) - 1));
  spfx_script_error_send(scripts->world, &event);
}

void scr_report_error(spfx_scripts *scripts, lua_State *thread, const scr_running *who) {
  report_error error;
  describe(scripts, thread, who, &error);
  int depth = lua_stackdepth(thread), level = 0;
  lua_Debug ar;
  scr_site site = {.path = who->path, .label = ""}, frame;
  while (level < depth && !frame_site(scripts, thread, level, &ar, &frame)) level++;
  if (level < depth) {
    site = frame;
    level++;
  }
  // An error of a coroutine the script made, or one passed on, began elsewhere than at the innermost frame.
  if (error.line && find_code(scripts, error.path, NULL) &&
      !(level && ar.currentline == error.line && !strcmp(ar.short_src, error.path))) {
    site = site_at(scripts, error.path, error.line, NULL);
    if (level) level--;
  }
  if (!site.path) site.path = who->path;
  if (scripts->limits.tripped && scripts->limits.where.line) site = scripts->limits.where;

  char message[1024];
  snprintf(message, sizeof(message), "%.*s%s%.*s", fitting(site.label, 400), site.label,
           *site.label ? ": " : "", fitting(error.message, 600), error.message);
  spfx_diag diag = {.severity = SPFX_ERROR,
                    .code = error.code,
                    .hint = error.hint,
                    .path = site.path,
                    .asset = site.asset,
                    .object = site.object,
                    .entity = who->entity,
                    .line = site.line};
  if (!diag.asset.value && who->module) diag.asset = who->module->script;
  if (deliver(scripts, &diag, message)) add_notes(scripts, thread, level, &diag);
  if (!scripts->limits.tripped) return;
  stop_module(scripts, who, &diag, error.message);
  // The script that called this one has done nothing wrong, so it gets a full allowance again.
  if (scripts->depth && scripts->running.module != who->module) scr_restart_steps(scripts);
}
