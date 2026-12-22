// The only C++ in the shader compiler: Slang has no C interface.
#include "shader/slang.h"

#include <SDL3/SDL.h>
#include <slang.h>

using namespace slang;

namespace {

// Holds one reference to a Slang object.
template <typename T> struct ref {
  T *ptr = nullptr;
  ref() = default;
  ref(const ref &) = delete;
  ref &operator=(const ref &) = delete;
  ~ref() {
    if (ptr) ptr->release();
  }
  T *operator->() const { return ptr; }
  T **out() { return &ptr; }
};

using create_session_fn = SlangResult (*)(const SlangGlobalSessionDesc *, IGlobalSession **);
using create_blob_fn = ISlangBlob *(*)(const void *, size_t);

bool same(SlangUUID const &a, SlangUUID const &b) {
  return memcmp(&a, &b, sizeof(a)) == 0;
}

// Lives on the stack for one compile, so reference counting does nothing.
struct file_system final : ISlangFileSystem {
  shd_reader reader;
  create_blob_fn create_blob;

  SLANG_NO_THROW SlangResult SLANG_MCALL queryInterface(SlangUUID const &id, void **out) override {
    if (same(id, ISlangUnknown::getTypeGuid()) || same(id, ISlangCastable::getTypeGuid()) ||
        same(id, ISlangFileSystem::getTypeGuid())) {
      *out = static_cast<ISlangFileSystem *>(this);
      return SLANG_OK;
    }
    *out = nullptr;
    return SLANG_E_NO_INTERFACE;
  }
  SLANG_NO_THROW uint32_t SLANG_MCALL addRef() override { return 1; }
  SLANG_NO_THROW uint32_t SLANG_MCALL release() override { return 1; }
  SLANG_NO_THROW void *SLANG_MCALL castAs(SlangUUID const &id) override {
    void *out = nullptr;
    queryInterface(id, &out);
    return out;
  }
  SLANG_NO_THROW SlangResult SLANG_MCALL loadFile(char const *path, ISlangBlob **out) override {
    *out = nullptr;
    spfx_str text = {nullptr, 0};
    if (!reader.read || !reader.read(reader.user, path, &text)) return SLANG_E_NOT_FOUND;
    *out = create_blob(text.len ? text.ptr : "\n", text.len ? text.len : 1);
    return *out ? SLANG_OK : SLANG_E_OUT_OF_MEMORY;
  }
};

void report_blob(IBlob *blob, const shd_slang_desc *desc) {
  if (!blob) return;
  spfx_str text = {static_cast<const char *>(blob->getBufferPointer()), blob->getBufferSize()};
  while (text.len && !text.ptr[text.len - 1]) text.len--;
  shd_slang_report(text, desc->path, desc->diag);
}

} // namespace

struct shd_slang {
  spfx_allocator allocator;
  SDL_SharedObject *library;
  IGlobalSession *global;
  create_blob_fn create_blob;
};

static char *copy_text(spfx_allocator a, const char *text) {
  size_t size = strlen(text) + 1;
  return static_cast<char *>(memcpy(bas_alloc(a, size), text, size));
}

shd_slang *shd_slang_open(spfx_allocator a, spfx_diag_sink diag) {
#if defined(_WIN32)
  static const char *const name = "slang-compiler.dll";
#elif defined(__APPLE__)
  static const char *const name = "libslang-compiler.0.2026.24.2.dylib";
#else
  static const char *const name = "libslang-compiler.so.0.2026.24.2";
#endif
  a = bas_allocator_or_default(a);
  const char *base = SDL_GetBasePath();
  char path[2048];
  SDL_snprintf(path, sizeof(path), "%s%s", base ? base : "", name);
  shd_slang *slang = static_cast<shd_slang *>(bas_alloc_zero(a, sizeof(shd_slang)));
  slang->allocator = a;
  slang->library = SDL_LoadObject(path);
  create_session_fn create = nullptr;
  if (slang->library) {
    create =
        reinterpret_cast<create_session_fn>(SDL_LoadFunction(slang->library, "slang_createGlobalSession2"));
    slang->create_blob =
        reinterpret_cast<create_blob_fn>(SDL_LoadFunction(slang->library, "slang_createBlob"));
  }
  SlangGlobalSessionDesc desc = {};
  if (!create || !slang->create_blob || SLANG_FAILED(create(&desc, &slang->global))) {
    spfx_diag d = {};
    d.code = "shader.no-compiler";
    d.hint = "Install the engine again. The shader compiler belongs in the same folder as the program.";
    bas_report(diag, d, "The shader compiler couldn't be loaded from %s.", path);
    shd_slang_close(slang);
    return nullptr;
  }
  return slang;
}

void shd_slang_close(shd_slang *slang) {
  if (!slang) return;
  if (slang->global) slang->global->release();
  // The library stays loaded: it keeps thread-local state that doesn't survive being unloaded.
  bas_free(slang->allocator, slang, sizeof(*slang));
}

bool shd_slang_compile(shd_slang *slang, const shd_slang_desc *desc, shd_slang_result *result) {
  *result = {};
  file_system files;
  files.reader = desc->reader;
  files.create_blob = slang->create_blob;

  CompilerOptionEntry options[4] = {};
  options[0].name = CompilerOptionName::EmitSpirvDirectly;
  options[0].value.intValue0 = 1;
  options[1].name = CompilerOptionName::Optimization;
  options[1].value.intValue0 = SLANG_OPTIMIZATION_LEVEL_DEFAULT;
  options[2].name = CompilerOptionName::DisableWarning; // "SPIR-V version too old": 1.0 is what we want.
  options[2].value.kind = CompilerOptionValueKind::String;
  options[2].value.stringValue0 = "50011";
  // Otherwise ddx and ddy alone raise the code to SPIR-V 1.4, which Vulkan 1.0 refuses. What shaders may use
  // is checked in bind.c instead.
  options[3].name = CompilerOptionName::IgnoreCapabilities;
  options[3].value.intValue0 = 1;

  TargetDesc target = {};
  target.format = SLANG_SPIRV;
  target.profile = slang->global->findProfile("spirv_1_0");
  target.compilerOptionEntries = options;
  target.compilerOptionEntryCount = 4;

  BAS_ARRAY(PreprocessorMacroDesc) macros = {};
  for (int i = 0; i < desc->macro_count; i++) {
    PreprocessorMacroDesc macro = {desc->macros[i].name, desc->macros[i].value};
    BAS_RESERVE_CXX(slang->allocator, &macros, macros.count + 1);
    macros.items[macros.count++] = macro;
  }

  SessionDesc session_desc = {};
  session_desc.targets = &target;
  session_desc.targetCount = 1;
  session_desc.defaultMatrixLayoutMode = SLANG_MATRIX_LAYOUT_COLUMN_MAJOR;
  session_desc.fileSystem = &files;
  session_desc.preprocessorMacros = macros.items;
  session_desc.preprocessorMacroCount = macros.count;
  session_desc.compilerOptionEntries = options + 2;
  session_desc.compilerOptionEntryCount = 2;

  bool ok = false;
  {
    ref<ISession> session;
    ref<IBlob> messages;
    char *source = static_cast<char *>(bas_alloc(slang->allocator, desc->source.len + 1));
    memcpy(source, desc->source.ptr, desc->source.len);
    source[desc->source.len] = 0;
    IModule *module = nullptr; // Owned by the session.
    if (SLANG_SUCCEEDED(slang->global->createSession(session_desc, session.out())))
      // The name holds a colon, which no import can spell: a file of any name stays importable.
      module = session->loadModuleFromSourceString("spfx:root", desc->path, source, messages.out());
    report_blob(messages.ptr, desc);
    ok = module != nullptr;

    for (int stage = 0; ok && stage < SHD_STAGE_COUNT; stage++) {
      if (!desc->entries[stage]) continue;
      ref<IEntryPoint> entry;
      ref<IComponentType> program, linked;
      ref<IBlob> entry_messages, link_messages, code_messages, code;
      SlangStage slang_stage = stage == SHD_VERTEX ? SLANG_STAGE_VERTEX : SLANG_STAGE_FRAGMENT;
      ok = SLANG_SUCCEEDED(module->findAndCheckEntryPoint(desc->entries[stage], slang_stage, entry.out(),
                                                          entry_messages.out()));
      report_blob(entry_messages.ptr, desc);
      if (!ok) break;
      IComponentType *parts[] = {module, entry.ptr};
      ok = SLANG_SUCCEEDED(session->createCompositeComponentType(parts, 2, program.out(), nullptr)) &&
           SLANG_SUCCEEDED(program->link(linked.out(), link_messages.out()));
      report_blob(link_messages.ptr, desc);
      if (!ok) break;
      ok = SLANG_SUCCEEDED(linked->getEntryPointCode(0, 0, code.out(), code_messages.out()));
      report_blob(code_messages.ptr, desc);
      if (!ok) break;
      size_t size = code->getBufferSize();
      result->code[stage] = static_cast<uint32_t *>(bas_alloc(slang->allocator, size));
      result->words[stage] = size / 4;
      memcpy(result->code[stage], code->getBufferPointer(), size);
    }
    if (ok) {
      int count = module->getDependencyFileCount();
      result->files = static_cast<char **>(bas_alloc_zero(slang->allocator, sizeof(char *) * (size_t)count));
      result->file_count = count;
      for (int i = 0; i < count; i++)
        result->files[i] = copy_text(slang->allocator, module->getDependencyFilePath(i));
    }
    bas_free(slang->allocator, source, desc->source.len + 1);
  }
  bas_free(slang->allocator, macros.items, sizeof(PreprocessorMacroDesc) * (size_t)macros.capacity);
  if (!ok) shd_slang_result_free(slang, result);
  return ok;
}

void shd_slang_result_free(shd_slang *slang, shd_slang_result *result) {
  for (int i = 0; i < SHD_STAGE_COUNT; i++) bas_free(slang->allocator, result->code[i], result->words[i] * 4);
  for (int i = 0; i < result->file_count; i++)
    bas_free(slang->allocator, result->files[i], strlen(result->files[i]) + 1);
  bas_free(slang->allocator, result->files, sizeof(char *) * (size_t)result->file_count);
  *result = {};
}
