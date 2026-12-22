# The runtime loads only cooked data

**Decision.** `libspfx` never parses PNG, glTF, TOML, Luau source or shader source. Tools cook them, and hand
them to a running program from memory while developing or from one pack file after export.

**Why.** One loading path, so a game that works in the editor works exported. The shipped program is smaller, and
hostile project files only ever meet parsers in the tools. Compiled scripts are accepted only from our own cooker,
because Luau doesn't check bytecode.

**Cost.** A C program that wants to load a project folder links `libspfx_tools` while developing.
