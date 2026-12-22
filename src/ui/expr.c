// Sums typed into numbers: + - * / ( ) with a decimal point. Two explicit stacks instead of recursion, so no
// input can run the program out of stack.
#include "ui/widgets.h"

#include <locale.h>
#include <stdlib.h>

#define EXPR_MAX_BYTES 256
#define EXPR_MAX_DEPTH 32 // Parentheses inside each other.

typedef struct sum {
  double values[EXPR_MAX_BYTES / 2 + 2]; // Two numbers are always an operator apart.
  char ops[EXPR_MAX_BYTES + 1];          // '(', the four operators, and 'n' for a minus sign.
  int value_count, op_count, depth;
} sum;

static int strength(char op) {
  return op == 'n' ? 3 : op == '*' || op == '/' ? 2 : op == '+' || op == '-' ? 1 : 0;
}

static void apply(sum *s) {
  char op = s->ops[--s->op_count];
  double *top = &s->values[s->value_count - 1];
  if (op == 'n') {
    *top = -*top;
    return;
  }
  double right = *top, *left = &s->values[--s->value_count - 1];
  *left = op == '+' ? *left + right : op == '-' ? *left - right : op == '*' ? *left * right : *left / right;
}

static bool digit(spfx_str text, size_t at) {
  return at < text.len && text.ptr[at] >= '0' && text.ptr[at] <= '9';
}

static size_t digits(spfx_str text, size_t at) {
  while (digit(text, at)) at++;
  return at;
}

// Reads a number. A single comma between digits is a decimal point, as much of the world writes it.
static bool number(spfx_str text, size_t *at, double *out) {
  size_t from = *at, whole = digits(text, from), end = whole, point = SIZE_MAX;
  if (end < text.len && text.ptr[end] == '.') {
    point = end;
    end = digits(text, end + 1);
  } else if (end < text.len && text.ptr[end] == ',' && whole > from && digit(text, end + 1)) {
    point = end;
    end = digits(text, end + 1);
  }
  if (whole == from && (point == SIZE_MAX || end == point + 1)) return false;
  if (end < text.len && (text.ptr[end] == 'e' || text.ptr[end] == 'E')) {
    size_t power = end + 1;
    if (power < text.len && (text.ptr[power] == '+' || text.ptr[power] == '-')) power++;
    if (digit(text, power)) end = digits(text, power);
  }
  // strtod rounds correctly but follows the program's locale, so it gets the point that locale expects.
  const char *local = localeconv()->decimal_point;
  char copy[EXPR_MAX_BYTES + 8];
  size_t length = 0;
  for (size_t i = from; i < end; i++) {
    if (i != point) {
      copy[length++] = text.ptr[i];
      continue;
    }
    for (const char *p = local; *p && length < EXPR_MAX_BYTES + 4; p++) copy[length++] = *p;
  }
  copy[length] = 0;
  *out = strtod(copy, NULL);
  *at = end;
  return true;
}

bool ui_expr_eval(spfx_str text, double *out) {
  if (!text.ptr || text.len > EXPR_MAX_BYTES) return false;
  sum s = {.value_count = 0};
  bool wants_value = true;
  for (size_t at = 0; at < text.len;) {
    char c = text.ptr[at];
    if (c == ' ' || c == '\t') {
      at++;
      continue;
    }
    if (wants_value) {
      if (c == '(') {
        if (++s.depth > EXPR_MAX_DEPTH) return false;
        s.ops[s.op_count++] = '(';
        at++;
      } else if (c == '-' || c == '+') {
        if (c == '-') s.ops[s.op_count++] = 'n';
        at++;
      } else {
        double value;
        if (!number(text, &at, &value)) return false;
        s.values[s.value_count++] = value;
        wants_value = false;
      }
    } else if (c == ')') {
      if (!s.depth--) return false;
      while (s.ops[s.op_count - 1] != '(') apply(&s);
      s.op_count--;
      at++;
    } else if (c == '+' || c == '-' || c == '*' || c == '/') {
      while (s.op_count && strength(s.ops[s.op_count - 1]) >= strength(c)) apply(&s);
      s.ops[s.op_count++] = c;
      wants_value = true;
      at++;
    } else {
      return false;
    }
  }
  if (wants_value || s.depth) return false;
  while (s.op_count) apply(&s);
  if (!isfinite(s.values[0])) return false;
  *out = s.values[0];
  return true;
}
