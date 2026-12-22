// What the two halves of the model importer share: model.c reads the file, model_mesh.c bakes its meshes.
#ifndef IMP_MODEL_H
#define IMP_MODEL_H

#include "import/import.h"

#include <cgltf.h>

#define IMP_MODEL_MAX_PRIMITIVES 16384u // In the file, and again in one baked mesh.
#define IMP_MODEL_PART_SIZE      64
// Decoded pictures and baked meshes of one file together.
#define IMP_MODEL_MAX_MEMORY ((uint64_t)1 << 30)

// Which objects show which mesh.
typedef struct imp_model_meshes {
  const cgltf_node **shown; // In file order.
  size_t count;
  const cgltf_node **grouped; // The same by mesh, those of mesh i from start[i] to start[i + 1].
  size_t *start;
  const char **names; // Of each mesh's part. NULL if nothing shows it.
} imp_model_meshes;

typedef struct imp_model {
  const imp_model_io *io;
  const char *path;
  spfx_id asset;
  float scale;
  bas_arena arena;
  cgltf_options options;
  cgltf_data *data;
  imp_model_meshes meshes;
  uint64_t memory; // Reserved so far.
  spfx_id *image_ids, *material_ids;
  bas_map names, twins; // Part names taken, and the next number for a name that repeats.
  char subject[96];     // What is being cooked, such as mesh "Body"; empty for the file as a whole.
  bool warned_shapes;
} imp_model;

// Each files a diagnostic that names the file and the subject. Those that return a value return false.
bool imp_model_fail(const imp_model *m, const char *code, const char *hint, const char *format, ...)
    SPFX_PRINTF(4, 5);
void imp_model_warn(const imp_model *m, const char *code, const char *hint, const char *format, ...)
    SPFX_PRINTF(4, 5);
bool imp_model_damaged(const imp_model *m, const char *what);
bool imp_model_too_large(const imp_model *m, const char *what); // "has too <what>"
// Sets memory aside before the work that fills it. False, with a diagnostic, if the file needs too much.
bool imp_model_reserve(imp_model *m, uint64_t bytes);
// Makes a part's name from what the file calls it, and the thing the subject.
void imp_model_part_name(imp_model *m, const char *folder, const char *kind, const char *raw, size_t index,
                         char out[IMP_MODEL_PART_SIZE]);

// Counts and names all meshes. Comes before anything is cooked.
bool imp_model_plan_meshes(imp_model *m);
// Bakes them. Needs the materials' IDs.
bool imp_model_cook_meshes(imp_model *m);

#endif
