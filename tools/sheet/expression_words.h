// What expression_shim.cpp says about a value: the words of a name, and the names it may have meant.
#ifndef SHT_EXPRESSION_WORDS_H
#define SHT_EXPRESSION_WORDS_H

#include "sheet/expression.h"

#include <cstring>

namespace sht {

inline std::string did_you_mean(const char *near, const std::string &before = "") {
  return near ? "Did you mean " + quoted(before + near) + "?" : std::string();
}

inline bool has_word(const char *list, const char *word) {
  return strstr(list, (" " + std::string(word) + " ").c_str());
}

inline std::string with_spaces(std::string name) {
  for (char &c : name)
    if (c == '_') c = ' ';
  return name;
}

inline std::string possessive(const std::string &thing) {
  return thing == "this" ? "its" : thing + "'s";
}

inline const char *kind_words(sht_kind kind) {
  switch (kind) {
  case SHT_NIL: return "nothing";
  case SHT_NUMBER: return "a number";
  case SHT_BOOL: return "true or false";
  case SHT_TEXT: return "a text";
  case SHT_VECTOR: return "a vector";
  case SHT_COLOR: return "a color";
  case SHT_ASSET: return "an asset";
  case SHT_ENTITY: return "an entity";
  case SHT_COMPONENT: return "a component";
  case SHT_ANY: break;
  }
  return "a value";
}

// The words of a field from a phrase such as "{entity} color" or "{entity} sprite is hidden".
inline void add_phrase(piece &out, const std::string &thing, const char *phrase) {
  const std::string start = "{entity} ";
  std::string rest = phrase;
  if (rest.compare(0, start.size(), start)) return;
  rest = rest.substr(start.size());
  size_t is = rest.compare(0, 3, "is ") ? rest.find(" is ") : 0;
  if (is == std::string::npos) {
    out.words = possessive(thing) + " " + rest;
    return;
  }
  out.subject = is ? possessive(thing) + " " + rest.substr(0, is) : thing;
  out.predicate = rest.substr(is ? is + 4 : 3);
  out.words = out.subject + " is " + out.predicate;
}

// A list of names that is freed at the end of the block, also when something is thrown.
struct known_names {
  const sht_names *names;
  sht_name_list list = {};
  explicit known_names(const sht_names *n) : names(n) {}
  known_names(const known_names &) = delete;
  known_names &operator=(const known_names &) = delete;
  ~known_names() { BAS_ARRAY_FREE(names->env->allocator, &list); }

  void add(const char *name) { sht_name_list_add(names, &list, name); }
  void add_words(const char *words) {
    while (*words) {
      size_t length = strcspn(words, " ");
      if (length) add(bas_arena_strdup(names->arena, spfx_str{words, length}));
      words += length + (words[length] == ' ');
    }
  }
  void add_members(bool functions) {
    size_t count = 0;
    const sht_member *members = sht_members(&count);
    for (size_t i = 0; i < count; i++)
      if (members[i].function == functions) add(members[i].name);
  }
  void add_functions(bool methods) {
    const spfx_function_info *function;
    for (uint32_t i = 0; (function = spfx_registry_function(names->env->registry, i)); i++) {
      bool method = false;
      if (sct_function_offered(function, &method) && method == methods) add(function->name);
    }
  }
  void add_variables(bool locals) {
    for (const sht_variable *v = names->variables; v; v = v->next)
      if (locals || !v->local) add(v->name);
  }
  std::string hint(const char *name, const std::string &before = "") const {
    return did_you_mean(sht_nearest(&list, name), before);
  }
};

} // namespace sht

#endif
