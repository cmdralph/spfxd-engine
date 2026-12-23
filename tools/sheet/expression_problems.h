// What Luau's parser found wrong with a value, said to someone who writes a value and not a file.
#ifndef SHT_EXPRESSION_PROBLEMS_H
#define SHT_EXPRESSION_PROBLEMS_H

#include "script/luau_shim.h"
#include "sheet/expression.h"

#include <cstring>

namespace sht {

using namespace Luau;

inline size_t offset_of(spfx_str text, Position at) {
  size_t offset = 0;
  for (unsigned line = 0; line < at.line && offset < text.len; offset++)
    if (text.ptr[offset] == '\n') line++;
  return offset + at.column;
}

// The text's first letter from here on that isn't a space, or its end.
inline size_t skip_spaces(spfx_str text, size_t i) {
  while (i < text.len && strchr(" \t\r\n", text.ptr[i])) i++;
  return i;
}

inline std::string shown(spfx_str text) {
  std::string start = text.len > 40 ? "This value" : quoted(std::string(text.ptr, text.len));
  for (char &c : start)
    if (static_cast<unsigned char>(c) < ' ') c = ' ';
  return start;
}

inline wrong more_than_one(spfx_str text, size_t offset) {
  if (offset < text.len && text.ptr[offset] == '=')
    return {shown(text) + " isn't a value.",
            "To compare, write ==. To change something, use the action `set`."};
  return {shown(text) + " is more than one value.",
          "Put an operator such as + or .. between them, or remove one."};
}

// What the parser found wrong, in the words of someone who writes a value and not a file.
inline wrong parse_problem(const ParseNodeResult<AstExpr> &parsed, spfx_str text) {
  const std::string start = shown(text);
  if (parsed.errors.empty()) return {start + " isn't one value.", ""};
  const ParseError &error = parsed.errors.front();
  const std::string message = error.getMessage();
  const size_t offset = offset_of(text, error.getLocation().begin);
  if (message == "Expected end of file") {
    size_t before = BAS_MIN(offset, text.len); // Of the token it skipped.
    while (before && strchr(" \t\r\n", text.ptr[before - 1])) before--;
    return more_than_one(text, before ? before - 1 : 0);
  }
  if (offset >= text.len || message.find("<eof>") != std::string::npos)
    return {start + " isn't finished.", "Something is missing at the end."};
  return {start + " can't be read. " + sct_sentence(message), ""};
}

} // namespace sht

#endif
