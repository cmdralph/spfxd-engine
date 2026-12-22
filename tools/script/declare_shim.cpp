// Reads what a script declares from its syntax tree, never by running it, and compiles it.
#include "script/luau_shim.h"

#include "Luau/BytecodeBuilder.h"
#include "Luau/Compiler.h"

#include <cmath>

#include <spfx/tools/document.h>

using namespace Luau;

namespace {

using field = spfx_script_declared_field;

const char *const usable_values =
    "The inspector reads this without running the script. Use a number, true or "
    "false, a text, vector.create, color.rgb or one of the spfx functions.";

struct color_name {
  const char *name;
  double value[4];
};
const color_name colors[] = {
    {"white", {1, 1, 1, 1}}, {"black", {0, 0, 0, 1}},  {"red", {1, 0, 0, 1}},         {"green", {0, 1, 0, 1}},
    {"blue", {0, 0, 1, 1}},  {"yellow", {1, 1, 0, 1}}, {"transparent", {0, 0, 0, 0}},
};

// The name in `library.name`, or NULL. A local of the same name isn't the library.
const char *member_of(AstExpr *expr, const char *library) {
  AstExprIndexName *index = expr->as<AstExprIndexName>();
  if (!index || index->op != '.') return nullptr;
  AstExprGlobal *global = index->expr->as<AstExprGlobal>();
  return global && global->name == library ? index->index.value : nullptr;
}

AstExprCall *fields_call(AstExpr *expr) {
  AstExprCall *call = sct_plain(expr)->as<AstExprCall>();
  if (!call) return nullptr;
  const char *name = member_of(call->func, "spfx");
  return name && !strcmp(name, "fields") ? call : nullptr;
}

std::string quoted(const char *name) {
  return std::string("\"") + name + "\"";
}

// Finds every call of spfx.fields.
struct call_finder : AstVisitor {
  std::vector<AstExprCall *> calls;
  bool visit(AstExprCall *node) override {
    if (fields_call(node)) calls.push_back(node);
    return true;
  }
};

struct reader : sct_reporter {
  const sct_names &names;
  bas_arena *arena;
  const ParseResult &parsed;
  std::vector<size_t> lines; // Where each line starts.
  std::vector<field> fields;
  std::vector<const char *> needs;
  std::vector<std::string> used;
  int32_t order = 0;
  bool ok = true;

  reader(const sct_source &from, spfx_diag_sink diag, const sct_names &outside, bas_arena *memory,
         const ParseResult &result)
      : sct_reporter{from, diag}, names(outside), arena(memory), parsed(result) {
    lines.push_back(0);
    for (size_t i = 0; i < from.text.len; i++)
      if (from.text.ptr[i] == '\n') lines.push_back(i + 1);
  }

  bool wrong(const Location &at, const char *hint, const std::string &message) {
    report(SPFX_ERROR, "script.declaration", at, hint, message);
    ok = false;
    return false;
  }
  // The parser has already said what's wrong with an expression it couldn't read.
  bool wrong_value(AstExpr *expr, const char *hint, const std::string &message) {
    if (!expr->is<AstExprError>()) return wrong(expr->location, hint, message);
    ok = false;
    return false;
  }

  char *keep(const AstArray<char> &text) { return bas_arena_strdup(arena, spfx_str{text.data, text.size}); }

  // ---- Constants ----

  static bool number(AstExpr *expr, double *out) {
    expr = sct_plain(expr);
    double sign = 1;
    if (AstExprUnary *unary = expr->as<AstExprUnary>()) {
      if (unary->op != AstExprUnary::Op::Minus) return false;
      sign = -1;
      expr = sct_plain(unary->expr);
    }
    AstExprConstantNumber *constant = expr->as<AstExprConstantNumber>();
    if (!constant || !std::isfinite(constant->value)) return false;
    *out = constant->value ? sign * constant->value : 0; // Never -0: one value has one form.
    return true;
  }

  static bool numbers(const AstArray<AstExpr *> &args, size_t least, size_t most, double *out) {
    if (args.size < least || args.size > most) return false;
    for (size_t i = 0; i < args.size; i++)
      if (!number(args.data[i], &out[i])) return false;
    return true;
  }

  static AstExprConstantString *text(AstExpr *expr) {
    AstExprConstantString *constant = sct_plain(expr)->as<AstExprConstantString>();
    return constant && !memchr(constant->value.data, 0, constant->value.size) &&
                   bas_utf8_valid(spfx_str{constant->value.data, constant->value.size})
               ? constant
               : nullptr;
  }

  static bool whole(double value) {
    return value >= INT32_MIN && value <= INT32_MAX && value == std::floor(value);
  }

  // ---- Values ----

  bool usage(AstExpr *expr, const char *form) {
    return wrong(expr->location,
                 "The values have to be written out: they can't be calculated or come from a variable.",
                 std::string("Write this as ") + form + ".");
  }

  bool string_value(field &f, AstExpr *expr, AstExprConstantString *value, double capacity,
                    const char *hint) {
    if (value->value.size >= capacity)
      return wrong(expr->location, hint,
                   quoted(f.name) + " starts as a text that doesn't fit: there's room for " +
                       std::to_string(static_cast<uint32_t>(capacity) - 1) + " bytes.");
    f.kind = SPFX_KIND_STRING;
    f.capacity = static_cast<uint32_t>(capacity);
    f.text = keep(value->value);
    return true;
  }

  bool ranged(field &f, AstExprCall *call, double low, double high, double value) {
    if (low >= high)
      return wrong(call->location, "Write the lowest value first.",
                   "The range of " + quoted(f.name) + " is empty.");
    if (value < low || value > high)
      return wrong(call->location, "Change the start value or the range.",
                   quoted(f.name) + " starts outside its own range.");
    f.min = low;
    f.max = high;
    return true;
  }

  bool range_value(field &f, AstExprCall *call) {
    AstExprConstantString *unit = call->args.size == 4 ? text(call->args.data[3]) : nullptr;
    AstArray<AstExpr *> args = call->args;
    if (args.size == 4) args.size = 3;
    double v[3];
    if (!numbers(args, 3, 3, v) || (call->args.size == 4 && !unit))
      return usage(call, "spfx.range(start, lowest, highest), or with a unit such as \"m/s\" at the end");
    f.kind = SPFX_KIND_F64;
    f.number[0] = v[0];
    if (unit) f.unit = keep(unit->value);
    return ranged(f, call, v[1], v[2], v[0]);
  }

  bool int_value(field &f, AstExprCall *call) {
    double v[3] = {0, INT32_MIN, INT32_MAX};
    if (!numbers(call->args, 1, 3, v))
      return usage(call, "spfx.int(start) or spfx.int(start, lowest, highest)");
    for (double part : v)
      if (!whole(part))
        return wrong(call->location, "Use whole numbers, or spfx.range for a number with a fraction.",
                     quoted(f.name) + " holds whole numbers of at most 2147483647.");
    f.kind = SPFX_KIND_I32;
    f.number[0] = v[0];
    return call->args.size == 1 || ranged(f, call, v[1], v[2], v[0]);
  }

  bool text_value(field &f, AstExprCall *call) {
    AstExprConstantString *start = call->args.size == 2 ? text(call->args.data[0]) : nullptr;
    double capacity = 0;
    if (!start || !number(call->args.data[1], &capacity)) return usage(call, "spfx.text(\"start\", bytes)");
    if (!whole(capacity) || capacity < 2 || capacity > SPFX_MAX_COMPONENT_SIZE)
      return wrong(call->location, nullptr, "A text can have from 2 to 4096 bytes.");
    return string_value(f, call, start, capacity, "Raise the number of bytes.");
  }

  bool choice_value(field &f, AstExprCall *call) {
    if (!call->args.size || call->args.size > SPFX_SCRIPT_MAX_CHOICES)
      return usage(call, "spfx.choice(\"first\", \"second\"), with at most 256 choices");
    const char **choices = BAS_ARENA_ARRAY(arena, const char *, call->args.size);
    for (size_t i = 0; i < call->args.size; i++) {
      AstExprConstantString *choice = text(call->args.data[i]);
      if (!choice) return usage(call, "spfx.choice(\"first\", \"second\")");
      if (!choice->value.size || choice->value.size > SPFX_SCRIPT_MAX_NAME)
        return wrong(choice->location, nullptr, "A choice has from 1 to 64 bytes.");
      choices[i] = keep(choice->value);
      for (size_t k = 0; k < i; k++)
        if (!strcmp(choices[k], choices[i]))
          return wrong(choice->location, "Remove one of them.",
                       quoted(f.name) + " has the choice " + quoted(choices[i]) + " twice.");
    }
    f.kind = SPFX_KIND_ENUM;
    f.choices = choices;
    f.choice_count = call->args.size;
    return true;
  }

  bool image_value(field &f, AstExprCall *call) {
    AstExprConstantString *path = call->args.size == 1 ? text(call->args.data[0]) : nullptr;
    if (call->args.size > 1 || (call->args.size && !path)) return usage(call, "spfx.image(\"art/hero.png\")");
    f.kind = SPFX_KIND_ASSET;
    f.asset_kind = "image";
    if (!path || !path->value.size) return true;
    const char *name = keep(path->value);
    if (name[0] == '@') return image_reference(f, path->location, name);
    if (!names.find) return true;
    f.asset = names.find(names.user, name);
    if (!f.asset.value)
      report(SPFX_WARNING, "script.missing-asset", path->location,
             "Check the path. It starts at the project folder, not at the script.",
             std::string("There's no file ") + quoted(name) + ", so " + quoted(f.name) + " starts empty.");
    return true;
  }

  // Generated code names an image by its ID, which stays right when the file moves.
  bool image_reference(field &f, const Location &at, const char *text) {
    spfx_ref ref;
    if (!spfx_ref_parse(text, &ref) || !ref.asset.value || ref.depth)
      return wrong(at, "Write the path of the image, like \"art/hero.png\".",
                   quoted(text) + " doesn't refer to an image.");
    f.asset = ref.part[0] ? spfx_id_derive_name(ref.asset, ref.part) : ref.asset;
    return true;
  }

  bool color_value(field &f, AstExprCall *call, const char *function) {
    f.kind = SPFX_KIND_COLOR;
    if (!strcmp(function, "rgb")) {
      f.number[3] = 1;
      if (!numbers(call->args, 3, 4, f.number)) return usage(call, "color.rgb(red, green, blue)");
      for (double part : f.number)
        if (part < 0 || part > 1)
          return wrong(call->location, "For numbers from 0 to 255, write color.hex(\"#ff8800\").",
                       "The parts of a color go from 0 to 1.");
      return true;
    }
    AstExprConstantString *hex = call->args.size == 1 ? text(call->args.data[0]) : nullptr;
    const char *form = "color.hex(\"#ff8800\"), or \"#ff880080\" to make it half transparent";
    if (!hex || (hex->value.size != 7 && hex->value.size != 9) || hex->value.data[0] != '#')
      return usage(call, form);
    f.number[3] = 1;
    for (size_t i = 1; i < hex->value.size; i++) {
      char c = hex->value.data[i];
      int digit = c >= '0' && c <= '9'   ? c - '0'
                  : c >= 'a' && c <= 'f' ? c - 'a' + 10
                  : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                         : -1;
      if (digit < 0) return usage(call, form);
      double &part = f.number[(i - 1) / 2];
      part = i % 2 ? digit * 16 : (part + digit) / 255;
    }
    return true;
  }

  // Reads one marker. stored turns false for what isn't a field of the component.
  bool marker(field &f, AstExprCall *call, const char *name, bool wrapped, bool *stored) {
    if (!strcmp(name, "range")) return range_value(f, call);
    if (!strcmp(name, "int")) return int_value(f, call);
    if (!strcmp(name, "text")) return text_value(f, call);
    if (!strcmp(name, "choice")) return choice_value(f, call);
    if (!strcmp(name, "image")) return image_value(f, call);
    if (!strcmp(name, "entity")) {
      f.kind = SPFX_KIND_ENTITY;
      return !call->args.size || usage(call, "spfx.entity()");
    }
    bool hidden = !strcmp(name, "hidden"), unsaved = !strcmp(name, "unsaved");
    if (hidden || unsaved) {
      if (call->args.size != 1) return usage(call, hidden ? "spfx.hidden(value)" : "spfx.unsaved(value)");
      f.flags |= hidden ? SPFX_FIELD_HIDDEN : SPFX_FIELD_NO_SAVE;
      return value(f, call->args.data[0], true, stored);
    }
    if (!strcmp(name, "was")) {
      AstExprConstantString *old = call->args.size == 2 ? text(call->args.data[0]) : nullptr;
      if (!old || f.was) return usage(call, "spfx.was(\"old_name\", value)");
      f.was = keep(old->value);
      if (!sct_good_name(f.was) || !strcmp(f.was, f.name))
        return wrong(old->location, "Write the name the field had before.",
                     quoted(f.was) + " can't be an earlier name of " + quoted(f.name) + ".");
      return value(f, call->args.data[1], true, stored);
    }
    if (!strcmp(name, "state")) {
      if (wrapped)
        return wrong(call->location, "Use spfx.state alone.",
                     "spfx.state is never shown or saved, so it can't be inside another spfx function.");
      *stored = false;
      return call->args.size == 1 || usage(call, "spfx.state(value)");
    }
    if (!strcmp(name, "sound") || !strcmp(name, "prefab") || !strcmp(name, "synced"))
      return wrong(call->location, "Remove it for now.",
                   std::string("spfx.") + name + " isn't available yet.");
    if (!strcmp(name, "fields"))
      return wrong(call->location, usable_values, "Fields can't hold other fields.");
    return unknown_marker(call->func->location, name);
  }

  bool unknown_marker(const Location &at, const char *name) {
    static const char *const markers[] = {"range",  "int",     "text", "choice", "entity", "image",
                                          "hidden", "unsaved", "was",  "state",  "need"};
    const char *near = sct_nearest(name, markers, sizeof(markers) / sizeof(markers[0]));
    std::string hint = near ? std::string("Did you mean spfx.") + near + "?" : usable_values;
    return wrong(at, hint.c_str(), std::string("There's no spfx.") + name + ".");
  }

  bool need(AstExprIndexName *index, bool wrapped) {
    const char *name = index->index.value;
    if (wrapped) return wrong(index->location, "Use spfx.need alone.", "A component isn't a value.");
    bool known = !names.components;
    for (size_t i = 0; i < names.component_count && !known; i++) known = !strcmp(names.components[i], name);
    if (!known || !sct_good_name(name)) {
      const char *near =
          names.components ? sct_nearest(name, names.components, names.component_count) : nullptr;
      std::string hint = near ? std::string("Did you mean spfx.need.") + near + "?" : "";
      return wrong(index->indexLocation, near ? hint.c_str() : nullptr,
                   "There's no component called " + quoted(name) + ".");
    }
    for (const char *other : needs)
      if (!strcmp(other, name)) return true;
    needs.push_back(bas_arena_strdup(arena, bas_str(name)));
    return true;
  }

  bool value(field &f, AstExpr *expr, bool wrapped, bool *stored) {
    expr = sct_plain(expr);
    if (number(expr, &f.number[0])) {
      f.kind = SPFX_KIND_F64;
      return true;
    }
    if (AstExprConstantBool *constant = expr->as<AstExprConstantBool>()) {
      f.kind = SPFX_KIND_BOOL;
      f.number[0] = constant->value;
      return true;
    }
    if (AstExprConstantString *constant = text(expr))
      return string_value(f, expr, constant, SCT_TEXT_SIZE,
                          "Write spfx.text(\"...\", bytes) to make room for more.");
    if (expr->is<AstExprConstantNil>())
      return wrong(expr->location, "For an entity that is set later, write spfx.entity().",
                   quoted(f.name) + " can't start as nil: the inspector wouldn't know what it holds.");
    if (AstExprCall *call = expr->as<AstExprCall>()) {
      if (const char *name = member_of(call->func, "spfx")) return marker(f, call, name, wrapped, stored);
      const char *function = member_of(call->func, "vector");
      if (function && !strcmp(function, "create")) {
        f.kind = SPFX_KIND_VEC3;
        if (!numbers(call->args, 2, 3, f.number)) return usage(expr, "vector.create(x, y, z)");
        for (double part : f.number)
          if (std::fabs(part) > 3.4e38)
            return wrong(expr->location, nullptr,
                         quoted(f.name) + " starts as a number too large for a vector.");
        return true;
      }
      function = member_of(call->func, "color");
      if (function && (!strcmp(function, "rgb") || !strcmp(function, "hex")))
        return color_value(f, call, function);
    }
    if (const char *constant = member_of(expr, "vector")) {
      bool one = !strcmp(constant, "one");
      if (one || !strcmp(constant, "zero")) {
        f.kind = SPFX_KIND_VEC3;
        for (int i = 0; i < 3; i++) f.number[i] = one;
        return true;
      }
    }
    if (const char *name = member_of(expr, "color"))
      for (const color_name &known : colors)
        if (!strcmp(name, known.name)) {
          f.kind = SPFX_KIND_COLOR;
          memcpy(f.number, known.value, sizeof(f.number));
          return true;
        }
    if (AstExprIndexName *index = expr->as<AstExprIndexName>()) {
      const char *library = member_of(index->expr, "spfx");
      if (library && !strcmp(library, "need")) {
        *stored = false;
        return need(index, wrapped);
      }
      if (const char *name = member_of(expr, "spfx")) {
        if (!strcmp(name, "need"))
          return wrong(expr->location, nullptr, "Say which component: spfx.need.sprite, for example.");
        return wrong(expr->location, usable_values,
                     std::string("spfx.") + name + " needs its values in brackets.");
      }
    }
    return wrong_value(expr, usable_values, quoted(f.name) + " doesn't start as a plain value.");
  }

  // ---- The declaration ----

  // The comment lines right above a line that starts with the field's name. The one with {} in it is how the
  // field reads as a sentence; the others explain it.
  void comment_above(const Location &key, field &f) {
    if (!first_on_line(key.begin)) return;
    const std::vector<Comment> &comments = parsed.commentLocations;
    size_t next = comments.size(), low = 0;
    while (low < next) { // The first comment that starts at the key or after it.
      size_t middle = (low + next) / 2;
      if (comments[middle].location.begin < key.begin)
        low = middle + 1;
      else
        next = middle;
    }
    size_t after = next;
    unsigned line = key.begin.line;
    for (; next > 0; next--) {
      const Comment &comment = comments[next - 1];
      if (comment.location.end.line + 1 != line || !first_on_line(comment.location.begin)) break;
      line = comment.location.begin.line;
    }
    std::string doc;
    for (; next < after; next++) {
      spfx_str rest = comment_text(comments[next]);
      while (rest.len) {
        const void *end = memchr(rest.ptr, '\n', rest.len);
        size_t length = end ? static_cast<size_t>(static_cast<const char *>(end) - rest.ptr) : rest.len;
        comment_line(trimmed(spfx_str{rest.ptr, length}), doc, f);
        length += end != nullptr;
        rest = spfx_str{rest.ptr + length, rest.len - length};
      }
    }
    if (!doc.empty()) f.doc = bas_arena_strdup(arena, spfx_str{doc.data(), doc.size()});
  }

  void comment_line(spfx_str text, std::string &doc, field &f) {
    std::string line(text.ptr, text.len);
    size_t hole = line.find("{}");
    if (!f.says && hole != std::string::npos && line.find("{}", hole + 2) == std::string::npos) {
      if (line.back() == '.') line.pop_back();
      f.says = bas_arena_strdup(arena, spfx_str{line.data(), line.size()});
      return;
    }
    if (!doc.empty() && !line.empty()) doc += ' ';
    doc += line;
  }

  static spfx_str trimmed(spfx_str text) {
    while (text.len && static_cast<unsigned char>(text.ptr[0]) <= ' ') text.ptr++, text.len--;
    while (text.len && static_cast<unsigned char>(text.ptr[text.len - 1]) <= ' ') text.len--;
    return text;
  }

  size_t offset(const Position &at) const {
    size_t start = at.line < lines.size() ? lines[at.line] : source.text.len;
    return BAS_MIN(start + at.column, source.text.len);
  }

  bool first_on_line(const Position &at) const {
    for (size_t i = offset(Position(at.line, 0)), end = offset(at); i < end; i++)
      if (source.text.ptr[i] != ' ' && source.text.ptr[i] != '\t') return false;
    return true;
  }

  spfx_str comment_text(const Comment &comment) const {
    size_t begin = offset(comment.location.begin), end = offset(comment.location.end);
    const char *t = source.text.ptr;
    if (comment.type == Lexeme::BlockComment) { // --[==[ text ]==]
      size_t bracket = begin + 3;
      while (bracket < end && t[bracket] == '=') bracket++;
      size_t closing = bracket + 1 - (begin + 2);
      begin = bracket + 1;
      end = end >= begin + closing ? end - closing : begin;
    } else {
      begin = BAS_MIN(begin + 2, end);
    }
    return trimmed(spfx_str{t + begin, end - begin});
  }

  bool field_name(const Location &at, const char *name) {
    static const char *const taken[] = {"entity", "run", "run_once", "stop", "source", "disabled", "started"};
    if (!sct_good_name(name))
      return wrong(at, "Use small letters, digits and _, starting with a letter: jump_height.",
                   quoted(name) + " can't be the name of a field.");
    bool reserved = !strncmp(name, "spfx_", 5);
    for (const char *other : taken) reserved = reserved || !strcmp(other, name);
    if (reserved)
      return wrong(at, "Give the field another name.",
                   quoted(name) + " already means something in every script.");
    for (const std::string &other : used)
      if (other == name)
        return wrong(at, "Rename or remove one of them.", "There are two fields named " + quoted(name) + ".");
    used.push_back(name);
    return true;
  }

  void read_fields(AstExprCall *call) {
    AstExprTable *table = call->args.size == 1 ? sct_plain(call->args.data[0])->as<AstExprTable>() : nullptr;
    if (!table) {
      wrong_value(call->args.size == 1 ? call->args.data[0] : call, usable_values,
                  "spfx.fields takes one table written out: spfx.fields({ speed = 6 }).");
      return;
    }
    for (const AstExprTable::Item &item : table->items) {
      if (used.size() == SCT_MAX_FIELDS) {
        wrong(item.value->location, "Split the script in two.", "A script can have at most 253 fields.");
        return;
      }
      if (item.kind != AstExprTable::Item::Kind::Record) {
        wrong_value(item.value, "Write name = value.", "Every field needs a name.");
        continue;
      }
      AstExprConstantString *key = item.key->as<AstExprConstantString>();
      std::string name(key->value.data, key->value.size);
      if (!field_name(key->location, name.c_str())) continue;
      field f = {};
      f.name = keep(key->value);
      f.line = key->location.begin.line + 1;
      comment_above(key->location, f);
      bool stored = true;
      if (value(f, item.value, false, &stored) && stored) fields.push_back(f);
    }
    for (const field &f : fields)
      for (const field &other : fields)
        if (f.was && !strcmp(f.was, other.name)) {
          Location at(Position(f.line - 1, 0), 0);
          wrong(at, "Only name a field that no longer exists.",
                quoted(f.name) + " can't have been " + quoted(f.was) +
                    ": there still is a field of that name.");
        }
  }

  void read_order(AstExpr *expr) {
    double number_value = 0;
    if (!number(expr, &number_value) || !whole(number_value)) {
      wrong_value(expr, "Scripts with a lower order run first. The usual order is 0.",
                  "The order of a script has to be a whole number, written out.");
      return;
    }
    order = static_cast<int32_t>(number_value);
  }

  void read_order_in(AstExprTable *table) {
    if (std::optional<AstExpr *> item = table->getRecord("order")) read_order(*item);
  }

  void read_module(AstStatBlock *root) {
    AstStatReturn *last =
        root->body.size ? root->body.data[root->body.size - 1]->as<AstStatReturn>() : nullptr;
    AstExpr *result = last && last->list.size ? sct_plain(last->list.data[0]) : nullptr;
    bool constant = result && (result->is<AstExprConstantNil>() || result->is<AstExprConstantBool>() ||
                               result->is<AstExprConstantNumber>() || result->is<AstExprConstantString>());
    if ((!result || constant) && parsed.errors.empty()) {
      Location at = last ? last->location : Location(root->location.end, 0);
      wrong(at, "End the file with `return` and the name of the table that holds tick or start.",
            "This script doesn't return its table.");
      return;
    }
    if (!result) return;
    if (AstExprTable *table = result->as<AstExprTable>()) read_order_in(table);
    AstExprLocal *module = result->as<AstExprLocal>();
    if (!module) return;
    for (AstStat *stat : root->body) {
      if (AstStatLocal *local = stat->as<AstStatLocal>()) {
        for (size_t i = 0; i < local->vars.size && i < local->values.size; i++)
          if (local->vars.data[i] == module->local)
            if (AstExprTable *table = sct_plain(local->values.data[i])->as<AstExprTable>())
              read_order_in(table);
      } else if (AstStatAssign *assign = stat->as<AstStatAssign>()) {
        for (size_t i = 0; i < assign->vars.size && i < assign->values.size; i++) {
          AstExprIndexName *index = assign->vars.data[i]->as<AstExprIndexName>();
          AstExprLocal *owner = index ? index->expr->as<AstExprLocal>() : nullptr;
          if (owner && owner->local == module->local && index->index == "order")
            read_order(assign->values.data[i]);
        }
      }
    }
  }

  void read(AstStatBlock *root) {
    call_finder finder;
    root->visit(&finder);
    AstExprCall *declaration = nullptr;
    for (AstStat *stat : root->body)
      if (AstStatLocal *local = stat->as<AstStatLocal>())
        for (AstExpr *expr : local->values)
          if (AstExprCall *call = fields_call(expr); call && !declaration) declaration = call;
    for (AstExprCall *call : finder.calls)
      if (call != declaration) {
        wrong(call->location, "Write it once, near the top: local fields = spfx.fields({ ... })",
              declaration ? "A script declares its fields only once."
                          : "spfx.fields has to stand at the top of the file, outside every function.");
        break;
      }
    if (declaration) read_fields(declaration);
    read_module(root);
    // A syntax error elsewhere leaves the declaration readable. One inside it doesn't, and without a
    // declaration nobody knows whether there should have been one.
    for (const ParseError &error : parsed.errors)
      if (!declaration || declaration->location.overlaps(error.getLocation()) ||
          declaration->location.contains(error.getLocation().begin))
        ok = false;
  }

  void finish(spfx_script_declaration *out) {
    field *kept = BAS_ARENA_ARRAY(arena, field, fields.size());
    for (size_t i = 0; i < fields.size(); i++) kept[i] = fields[i];
    const char **kept_needs = BAS_ARENA_ARRAY(arena, const char *, needs.size());
    for (size_t i = 0; i < needs.size(); i++) kept_needs[i] = needs[i];
    *out = spfx_script_declaration{kept, fields.size(), kept_needs, needs.size(), order};
  }
};

// Options written into a file must not change what the engine relies on: the same steps in development and in
// the exported game, and no arithmetic by this machine's math library while compiling.
struct option_remover : AstVisitor {
  bool visit(AstExprFunction *node) override {
    node->attributes.size = 0;
    return true;
  }
};

spfx_bytes compile_tree(ParseResult &parsed, AstNameTable &names, bas_arena *arena, bool strip) {
  parsed.hotcomments.clear();
  option_remover remover;
  parsed.root->visit(&remover);
  CompileOptions options;
  options.optimizationLevel = 1;
  options.debugLevel = strip ? 1 : 2; // 1: lines and names of functions; 2: also those of locals.
  BytecodeBuilder builder;
  compileOrThrow(builder, parsed, names, options);
  const std::string &code = builder.getBytecode();
  void *copy = bas_arena_alloc(arena, code.size());
  memcpy(copy, code.data(), code.size());
  return spfx_bytes{copy, code.size()};
}

const char *const too_large = "It's too large, or this computer has run out of memory.";

} // namespace

static bool readable(const sct_reporter &out, const sct_source *source) {
  const char *problem = source->text.len > SCT_MAX_SOURCE ? "This script is too large."
                        : !bas_utf8_valid(source->text)   ? "This file isn't UTF-8 text."
                        : source->text.len && memchr(source->text.ptr, 0, source->text.len)
                            ? "This file holds a zero byte."
                            : nullptr;
  if (problem)
    out.report(SPFX_ERROR, "script.unreadable", Location(), "Save it again as plain UTF-8 text.", problem);
  return !problem;
}

static bool read_here(const sct_source *source, const sct_names *names, bas_arena *arena, spfx_diag_sink diag,
                      spfx_script_declaration *declaration, spfx_bytes *code, bool strip) {
  *declaration = spfx_script_declaration{};
  if (code) *code = spfx_bytes{};
  sct_reporter out = {*source, diag};
  try {
    if (!readable(out, source)) return false;
    Allocator allocator;
    AstNameTable name_table(allocator);
    ParseOptions options;
    options.captureComments = true;
    const char *text = source->text.len ? source->text.ptr : "";
    ParseResult parsed = Parser::parse(text, source->text.len, name_table, allocator, options);
    if (code && !parsed.errors.empty()) { // The first one causes most of the others.
      const ParseError &error = parsed.errors.front();
      out.report(SPFX_ERROR, "script.syntax", error.getLocation(), nullptr, sct_sentence(error.getMessage()));
      return false;
    }
    if (!parsed.root) return false;
    reader r(*source, diag, *names, arena, parsed);
    r.read(parsed.root);
    r.finish(declaration);
    if (code && r.ok) *code = compile_tree(parsed, name_table, arena, strip);
    return r.ok;
  } catch (const CompileError &error) {
    out.report(SPFX_ERROR, "script.too-complex", error.getLocation(), "Split it into smaller functions.",
               sct_sentence(error.what()));
  } catch (const std::exception &) {
    out.report(SPFX_ERROR, "script.too-complex", Location(), too_large, "This script can't be compiled.");
  }
  return false;
}

bool sct_read(const sct_source *source, const sct_names *names, bas_arena *arena, spfx_diag_sink diag,
              spfx_script_declaration *declaration, spfx_bytes *code, bool strip) {
  bool ok = false;
  sct_reporter out = {*source, diag};
  if (sct_deep([&] { ok = read_here(source, names, arena, diag, declaration, code, strip); }, &out))
    return ok;
  *declaration = spfx_script_declaration{};
  if (code) *code = spfx_bytes{};
  return false;
}
