// The pack an exported game carries: every cooked asset in one file (spfx/blob.h). Hostile input.
#ifndef AST_PACK_H
#define AST_PACK_H

#include <spfx/blob.h>

#define AST_PACK_NAME "game.spfxpack"

// Reads a pack through SDL, checks it and serves it as a source. NULL, with a diagnostic, if it can't be read
// or is damaged. With path NULL it's the one beside the program, "game.spfxpack" (in a macOS app in its
// Resources), and if there's none the result is NULL without a diagnostic.
//
// Its assets are always ready and never change, and its bytes stay valid until it's closed.
const spfx_asset_source *ast_pack_open(const char *path, spfx_allocator allocator, spfx_diag_sink diag);
// The same for a pack in memory, which is borrowed until it's closed.
const spfx_asset_source *ast_pack_open_bytes(spfx_bytes bytes, spfx_allocator allocator, spfx_diag_sink diag);
// Where a pack beside the program is looked for, with a slash at the end. "" if the system doesn't say.
const char *ast_pack_folder(void);
void ast_pack_close(const spfx_asset_source *pack); // NULL is ignored.

#endif
