// The importers every project has for the engine's own files.
#include "import/import.h"

bool imp_add_engine_importers(spfx_project *project) {
  return spfx_project_add_importer(project, &imp_image_importer) &&
         spfx_project_add_importer(project, &imp_model_importer) &&
         spfx_project_add_importer(project, &imp_material_importer) &&
         spfx_project_add_importer(project, &imp_settings_importer) &&
         spfx_project_add_importer(project, imp_scene_importer(project));
}
