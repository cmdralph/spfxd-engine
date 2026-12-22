// One part of a value as expression_shim.cpp prints it, and what it knows about whether an entity is there.
//
// Luau takes the entity that stands for nobody for true, and so it does a despawned one. A sheet asks `alive`
// wherever only the truth of a value counts. Asking names the value once more, so it can't be done for
// something that does something each time it's called.
#ifndef SHT_EXPRESSION_H
#define SHT_EXPRESSION_H

#include "sheet/sheet.h"

#include <string>

namespace sht {

struct wrong {
  std::string problem, hint;
};

enum class place { none, writable, read_only, foreign, vector_part };

// One part of a value, printed three ways.
struct piece {
  std::string code, typed, words, subject, predicate, owner, field;
  std::string first; // What has to run once before `code` can be asked: see sht_value.
  sht_type type = {};
  int priority = SHT_WORD_BINDS; // Of the operator at the top. Higher binds stronger.
  place at = place::none;
  bool constant = false;
  bool effect = false;   // It calls something that may do something.
  std::string part_hint; // For a vector: what to write to set one part of it, without the part's name.
};

inline std::string quoted(const std::string &text) {
  return "`" + text + "`";
}

inline std::string bracketed(const std::string &code, int priority, int binds) {
  return priority < binds ? "(" + code + ")" : code;
}

inline bool can_be_nil(const sht_type &type) {
  return type.kind == SHT_NIL || type.maybe || type.gone;
}

// An entity that may be missing although Luau takes it for true.
inline bool needs_asking(const sht_type &type) {
  return type.kind == SHT_ENTITY && (type.nobody || type.gone);
}

inline wrong twice(const piece &value) {
  return {quoted(value.typed) + " would be called twice here.",
          "Store it in a variable first, with the action `set`, and use the variable here."};
}

// The test for an entity that needs asking. priority: of the operator at its top. One that can also be nil is
// compared with nil first, not just named: the type checker warns about an entity used as a condition.
inline std::string there(const piece &value, int *priority) {
  const std::string code = bracketed(value.code, value.priority, SHT_WORD_BINDS);
  *priority = value.type.gone ? SHT_AND_BINDS : SHT_WORD_BINDS;
  if (!value.type.gone) return code + ".alive";
  if (value.effect) throw twice(value);
  return code + " ~= nil and " + (value.type.maybe ? "(" + code + " :: Entity)" : code) + ".alive";
}

// Beside a value that can be nil, the entity for nobody becomes nil too, so that one test does for both.
inline piece nil_for_nobody(const piece &value) {
  if (value.effect) throw twice(value);
  int priority = 0;
  piece out = value;
  out.code = "if " + there(value, &priority) + " then " + value.code + " else nil";
  out.type.nobody = false;
  out.type.maybe = true;
  out.priority = 0;
  return out;
}

} // namespace sht

#endif
