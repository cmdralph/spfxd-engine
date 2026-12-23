// The OpenGL functions the backend calls, loaded through SDL so that nothing links against a GL library.
// Every one exists in 4.1 core and in ES 3.0. The constants come from SDL's copy of the Khronos headers.
#ifndef GFX_GL_API_H
#define GFX_GL_API_H

#include <SDL3/SDL_opengl.h>
#include <stdbool.h>

// X(return type, name without "gl", parameters)
#define GFX_GL_FUNCTIONS(X)                                                                                  \
  X(void, ActiveTexture, (GLenum unit))                                                                      \
  X(void, AttachShader, (GLuint program, GLuint shader))                                                     \
  X(void, BindBuffer, (GLenum target, GLuint buffer))                                                        \
  X(void, BindBufferRange, (GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size))   \
  X(void, BindFramebuffer, (GLenum target, GLuint framebuffer))                                              \
  X(void, BindRenderbuffer, (GLenum target, GLuint buffer))                                                  \
  X(void, BindSampler, (GLuint unit, GLuint sampler))                                                        \
  X(void, BindTexture, (GLenum target, GLuint texture))                                                      \
  X(void, BindVertexArray, (GLuint array))                                                                   \
  X(void, BlendFunc, (GLenum source, GLenum destination))                                                    \
  X(void, BlendFuncSeparate,                                                                                 \
    (GLenum color_source, GLenum color_target, GLenum alpha_source, GLenum alpha_target))                    \
  X(void, BlitFramebuffer,                                                                                   \
    (GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, GLint dy1,                 \
     GLbitfield mask, GLenum filter))                                                                        \
  X(void, BufferData, (GLenum target, GLsizeiptr size, const void *data, GLenum usage))                      \
  X(void, BufferSubData, (GLenum target, GLintptr offset, GLsizeiptr size, const void *data))                \
  X(GLenum, CheckFramebufferStatus, (GLenum target))                                                         \
  X(void, ClearBufferfv, (GLenum buffer, GLint index, const GLfloat *value))                                 \
  X(GLenum, ClientWaitSync, (GLsync sync, GLbitfield flags, GLuint64 timeout))                               \
  X(void, CompileShader, (GLuint shader))                                                                    \
  X(GLuint, CreateProgram, (void))                                                                           \
  X(GLuint, CreateShader, (GLenum stage))                                                                    \
  X(void, CullFace, (GLenum face))                                                                           \
  X(void, DeleteBuffers, (GLsizei count, const GLuint *buffers))                                             \
  X(void, DeleteFramebuffers, (GLsizei count, const GLuint *framebuffers))                                   \
  X(void, DeleteProgram, (GLuint program))                                                                   \
  X(void, DeleteRenderbuffers, (GLsizei count, const GLuint *buffers))                                       \
  X(void, DeleteSamplers, (GLsizei count, const GLuint *samplers))                                           \
  X(void, DeleteShader, (GLuint shader))                                                                     \
  X(void, DeleteSync, (GLsync sync))                                                                         \
  X(void, DeleteTextures, (GLsizei count, const GLuint *textures))                                           \
  X(void, DeleteVertexArrays, (GLsizei count, const GLuint *arrays))                                         \
  X(void, DepthFunc, (GLenum function))                                                                      \
  X(void, DepthMask, (GLboolean write))                                                                      \
  X(void, Disable, (GLenum capability))                                                                      \
  X(void, DisableVertexAttribArray, (GLuint location))                                                       \
  X(void, DrawBuffers, (GLsizei count, const GLenum *buffers))                                               \
  X(void, DrawElementsInstanced,                                                                             \
    (GLenum mode, GLsizei count, GLenum type, const void *offset, GLsizei instances))                        \
  X(void, Enable, (GLenum capability))                                                                       \
  X(void, EnableVertexAttribArray, (GLuint location))                                                        \
  X(GLsync, FenceSync, (GLenum condition, GLbitfield flags))                                                 \
  X(void, Finish, (void))                                                                                    \
  X(void, Flush, (void))                                                                                     \
  X(void, FlushMappedBufferRange, (GLenum target, GLintptr offset, GLsizeiptr size))                         \
  X(void, FramebufferRenderbuffer, (GLenum target, GLenum attachment, GLenum buffer_target, GLuint buffer))  \
  X(void, FramebufferTexture2D,                                                                              \
    (GLenum target, GLenum attachment, GLenum texture_target, GLuint texture, GLint level))                  \
  X(void, FrontFace, (GLenum winding))                                                                       \
  X(void, GenBuffers, (GLsizei count, GLuint * buffers))                                                     \
  X(void, GenFramebuffers, (GLsizei count, GLuint * framebuffers))                                           \
  X(void, GenRenderbuffers, (GLsizei count, GLuint * buffers))                                               \
  X(void, GenSamplers, (GLsizei count, GLuint * samplers))                                                   \
  X(void, GenTextures, (GLsizei count, GLuint * textures))                                                   \
  X(void, GenVertexArrays, (GLsizei count, GLuint * arrays))                                                 \
  X(GLenum, GetError, (void))                                                                                \
  X(void, GetIntegerv, (GLenum name, GLint * value))                                                         \
  X(void, GetProgramInfoLog, (GLuint program, GLsizei size, GLsizei * length, char *log))                    \
  X(void, GetProgramiv, (GLuint program, GLenum name, GLint * value))                                        \
  X(void, GetShaderInfoLog, (GLuint shader, GLsizei size, GLsizei * length, char *log))                      \
  X(void, GetShaderiv, (GLuint shader, GLenum name, GLint * value))                                          \
  X(const GLubyte *, GetString, (GLenum name))                                                               \
  X(GLuint, GetUniformBlockIndex, (GLuint program, const char *name))                                        \
  X(GLint, GetUniformLocation, (GLuint program, const char *name))                                           \
  X(void, LinkProgram, (GLuint program))                                                                     \
  X(void *, MapBufferRange, (GLenum target, GLintptr offset, GLsizeiptr size, GLbitfield access))            \
  X(void, PixelStorei, (GLenum name, GLint value))                                                           \
  X(void, ReadBuffer, (GLenum buffer))                                                                       \
  X(void, ReadPixels,                                                                                        \
    (GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void *pixels))             \
  X(void, RenderbufferStorageMultisample,                                                                    \
    (GLenum target, GLsizei samples, GLenum format, GLsizei width, GLsizei height))                          \
  X(void, SamplerParameteri, (GLuint sampler, GLenum name, GLint value))                                     \
  X(void, Scissor, (GLint x, GLint y, GLsizei width, GLsizei height))                                        \
  X(void, ShaderSource, (GLuint shader, GLsizei count, const char *const *texts, const GLint *lengths))      \
  X(void, TexImage2D,                                                                                        \
    (GLenum target, GLint level, GLint internal, GLsizei width, GLsizei height, GLint border, GLenum format, \
     GLenum type, const void *pixels))                                                                       \
  X(void, TexImage3D,                                                                                        \
    (GLenum target, GLint level, GLint internal, GLsizei width, GLsizei height, GLsizei depth, GLint border, \
     GLenum format, GLenum type, const void *pixels))                                                        \
  X(void, TexParameteri, (GLenum target, GLenum name, GLint value))                                          \
  X(void, TexSubImage2D,                                                                                     \
    (GLenum target, GLint level, GLint x, GLint y, GLsizei width, GLsizei height, GLenum format,             \
     GLenum type, const void *pixels))                                                                       \
  X(void, TexSubImage3D,                                                                                     \
    (GLenum target, GLint level, GLint x, GLint y, GLint z, GLsizei width, GLsizei height, GLsizei depth,    \
     GLenum format, GLenum type, const void *pixels))                                                        \
  X(void, Uniform1i, (GLint location, GLint value))                                                          \
  X(void, UniformBlockBinding, (GLuint program, GLuint index, GLuint binding))                               \
  X(GLboolean, UnmapBuffer, (GLenum target))                                                                 \
  X(void, UseProgram, (GLuint program))                                                                      \
  X(void, VertexAttribDivisor, (GLuint location, GLuint divisor))                                            \
  X(void, VertexAttribIPointer,                                                                              \
    (GLuint location, GLint size, GLenum type, GLsizei stride, const void *offset))                          \
  X(void, VertexAttribPointer,                                                                               \
    (GLuint location, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *offset))    \
  X(void, Viewport, (GLint x, GLint y, GLsizei width, GLsizei height))

typedef struct gl_api {
#define GFX_GL_MEMBER(result, name, parameters) result(APIENTRY *name) parameters;
  GFX_GL_FUNCTIONS(GFX_GL_MEMBER)
#undef GFX_GL_MEMBER
  // ES 3.0 only: 4.1 has no way to say that an attachment's content is no longer needed. NULL there.
  void(APIENTRY *InvalidateFramebuffer)(GLenum target, GLsizei count, const GLenum *attachments);
  // From a robustness extension, or NULL where the driver can't report a lost context.
  GLenum(APIENTRY *GetGraphicsResetStatus)(void);
} gl_api;

// Needs a current context. False, with the reason in SDL_GetError(), if the driver lacks a function.
bool gfx_gl_load(gl_api *api, bool es);

#endif
