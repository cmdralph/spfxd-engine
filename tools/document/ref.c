// References: "@asset[#id[/id]][:part][ hint]" or "#id[/id][ hint]".
#include "document/model.h"

#include <stdio.h>

static bool take_id(const char **at, spfx_id *out) {
  char text[SPFX_ID_TEXT_SIZE];
  size_t len = 0;
  for (; len < SPFX_ID_TEXT_SIZE - 1 && (*at)[len]; len++) text[len] = (*at)[len];
  text[len] = 0;
  *out = spfx_id_parse(text);
  if (!out->value) return false;
  *at += len;
  return true;
}

static bool is_part_char(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
         c == '/' || c == '-';
}

bool spfx_ref_parse(const char *text, spfx_ref *out) {
  *out = (spfx_ref){0};
  if (!text) return false;
  spfx_ref ref = {0};
  const char *at = text;
  if (*at == '@') {
    at++;
    if (!take_id(&at, &ref.asset)) return false;
  } else if (*at != '#') {
    return false;
  }
  if (*at == '#') {
    do {
      at++;
      if (ref.depth == SPFX_REF_DEPTH || !take_id(&at, &ref.object[ref.depth])) return false;
      ref.depth++;
    } while (*at == '/');
  }
  if (*at == ':' && ref.asset.value) {
    at++;
    size_t len = 0;
    while (is_part_char(at[len])) len++;
    if (!len || len >= sizeof(ref.part)) return false;
    memcpy(ref.part, at, len);
    at += len;
  }
  if (*at && *at != ' ') return false;
  *out = ref;
  return true;
}

size_t spfx_ref_format(const spfx_ref *ref, const char *hint, char *out, size_t size) {
  // The longest reference without its hint: an asset, eight objects and a part.
  char text[1 + 12 + SPFX_REF_DEPTH * 13 + 1 + sizeof(ref->part)], id[SPFX_ID_TEXT_SIZE];
  size_t len = 0;
  if (ref->asset.value) {
    spfx_id_format(ref->asset, id);
    len += (size_t)snprintf(text + len, sizeof(text) - len, "@%s", id);
  }
  for (uint32_t i = 0; i < ref->depth && i < SPFX_REF_DEPTH; i++) {
    spfx_id_format(ref->object[i], id);
    len += (size_t)snprintf(text + len, sizeof(text) - len, "%c%s", i ? '/' : '#', id);
  }
  if (ref->asset.value && ref->part[0]) {
    len += (size_t)snprintf(text + len, sizeof(text) - len, ":%.*s", (int)sizeof(ref->part) - 1, ref->part);
  }
  text[len] = 0;
  bool hinted = len && hint && hint[0];
  int needed = snprintf(out, size, "%s%s%s", text, hinted ? " " : "", hinted ? hint : "");
  return needed < 0 ? 0 : (size_t)needed;
}
