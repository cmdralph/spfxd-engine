// How the id of a sheet's variable travels with its field: as an earlier name that no field can have, because
// names that begin with spfx_ are the engine's. A new version of the sheet finds the variable by it after a
// rename. Written by the sheet compiler (tools/script/compile.c), read by reload.c.
#ifndef SCR_FIELD_ID_H
#define SCR_FIELD_ID_H

#define SCR_FIELD_ID_PREFIX "spfx_id_" // Followed by the id as project files write it.

#endif
