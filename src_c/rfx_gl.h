#ifndef RFX_GL_H
#define RFX_GL_H

#include <stdbool.h>

#if defined(__linux__)
#include <GLES3/gl3.h>
static inline bool rfx_gl_load(void) { return true; }
#else
#define GL_GLEXT_PROTOTYPES 0
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#if !defined(__glext_h_) && !defined(__gl_glext_h_)
#include <SDL3/SDL_opengl_glext.h>
#endif

#ifndef GL_COMPRESSED_RGBA8_ETC2_EAC
#define GL_COMPRESSED_RGBA8_ETC2_EAC 0x9278
#endif
#ifndef GL_TEXTURE_2D_ARRAY
#define GL_TEXTURE_2D_ARRAY 0x8C1A
#endif
#ifndef GL_TEXTURE_3D
#define GL_TEXTURE_3D 0x806F
#endif
#ifndef GL_RG
#define GL_RG 0x8227
#endif
#ifndef GL_RG8
#define GL_RG8 0x822B
#endif
#ifndef GL_R8
#define GL_R8 0x8229
#endif
#ifndef GL_TEXTURE_WRAP_R
#define GL_TEXTURE_WRAP_R 0x8072
#endif
#ifndef GL_DRAW_FRAMEBUFFER
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#endif
#ifndef GL_READ_FRAMEBUFFER
#define GL_READ_FRAMEBUFFER 0x8CA8
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_DEPTH_ATTACHMENT
#define GL_DEPTH_ATTACHMENT 0x8D00
#endif
#ifndef GL_DEPTH_COMPONENT16
#define GL_DEPTH_COMPONENT16 0x81A5
#endif
#ifndef GL_RENDERBUFFER
#define GL_RENDERBUFFER 0x8D41
#endif
#ifndef GL_RENDERBUFFER_BINDING
#define GL_RENDERBUFFER_BINDING 0x8CA7
#endif
#ifndef GL_DRAW_FRAMEBUFFER_BINDING
#define GL_DRAW_FRAMEBUFFER_BINDING 0x8CA6
#endif
#ifndef GL_READ_FRAMEBUFFER_BINDING
#define GL_READ_FRAMEBUFFER_BINDING 0x8CAA
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_CONSTANT_ALPHA
#define GL_CONSTANT_ALPHA 0x8003
#endif
#ifndef GL_ONE_MINUS_CONSTANT_ALPHA
#define GL_ONE_MINUS_CONSTANT_ALPHA 0x8004
#endif
#ifndef GL_SAMPLES
#define GL_SAMPLES 0x80A9
#endif
#ifndef GL_COLOR
#define GL_COLOR 0x1800
#endif
#ifndef GL_UNPACK_ROW_LENGTH
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#endif
#ifndef GL_PIXEL_UNPACK_BUFFER
#define GL_PIXEL_UNPACK_BUFFER 0x88EC
#endif
#ifndef GL_STREAM_DRAW
#define GL_STREAM_DRAW 0x88E0
#endif
#ifndef GL_MAP_WRITE_BIT
#define GL_MAP_WRITE_BIT 0x0002
#endif
#ifndef GL_MAP_INVALIDATE_BUFFER_BIT
#define GL_MAP_INVALIDATE_BUFFER_BIT 0x0008
#endif
#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif

/* Define RFX_GL_IMPL in exactly one translation unit. */
#define RFX_GL_FUNCTIONS(X) \
    X(PFNGLACTIVETEXTUREPROC, glActiveTexture) \
    X(PFNGLATTACHSHADERPROC, glAttachShader) \
    X(PFNGLBINDATTRIBLOCATIONPROC, glBindAttribLocation) \
    X(PFNGLBINDBUFFERPROC, glBindBuffer) \
    X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) \
    X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer) \
    X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) \
    X(PFNGLBLENDCOLORPROC, glBlendColor) \
    X(PFNGLBLENDFUNCSEPARATEPROC, glBlendFuncSeparate) \
    X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer) \
    X(PFNGLBUFFERDATAPROC, glBufferData) \
    X(PFNGLBUFFERSUBDATAPROC, glBufferSubData) \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus) \
    X(PFNGLCLEARBUFFERFVPROC, glClearBufferfv) \
    X(PFNGLCOMPILESHADERPROC, glCompileShader) \
    X(PFNGLCOMPRESSEDTEXIMAGE2DPROC, glCompressedTexImage2D) \
    X(PFNGLCOMPRESSEDTEXSUBIMAGE2DPROC, glCompressedTexSubImage2D) \
    X(PFNGLCOMPRESSEDTEXSUBIMAGE3DPROC, glCompressedTexSubImage3D) \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram) \
    X(PFNGLCREATESHADERPROC, glCreateShader) \
    X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers) \
    X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers) \
    X(PFNGLDELETEPROGRAMPROC, glDeleteProgram) \
    X(PFNGLDELETERENDERBUFFERSPROC, glDeleteRenderbuffers) \
    X(PFNGLDELETESHADERPROC, glDeleteShader) \
    X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays) \
    X(PFNGLDRAWARRAYSINSTANCEDPROC, glDrawArraysInstanced) \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D) \
    X(PFNGLGENBUFFERSPROC, glGenBuffers) \
    X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) \
    X(PFNGLGENERATEMIPMAPPROC, glGenerateMipmap) \
    X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers) \
    X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays) \
    X(PFNGLGETATTRIBLOCATIONPROC, glGetAttribLocation) \
    X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog) \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) \
    X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv) \
    X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram) \
    X(PFNGLMAPBUFFERRANGEPROC, glMapBufferRange) \
    X(PFNGLUNMAPBUFFERPROC, glUnmapBuffer) \
    X(PFNGLRENDERBUFFERSTORAGEPROC, glRenderbufferStorage) \
    X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, glRenderbufferStorageMultisample) \
    X(PFNGLSHADERSOURCEPROC, glShaderSource) \
    X(PFNGLTEXIMAGE3DPROC, glTexImage3D) \
    X(PFNGLTEXSUBIMAGE3DPROC, glTexSubImage3D) \
    X(PFNGLUNIFORM1FPROC, glUniform1f) \
    X(PFNGLUNIFORM1IPROC, glUniform1i) \
    X(PFNGLUNIFORM2FPROC, glUniform2f) \
    X(PFNGLUNIFORM2FVPROC, glUniform2fv) \
    X(PFNGLUNIFORM3FPROC, glUniform3f) \
    X(PFNGLUNIFORM3FVPROC, glUniform3fv) \
    X(PFNGLUNIFORM4FPROC, glUniform4f) \
    X(PFNGLUNIFORM4FVPROC, glUniform4fv) \
    X(PFNGLUNIFORMMATRIX4FVPROC, glUniformMatrix4fv) \
    X(PFNGLUSEPROGRAMPROC, glUseProgram) \
    X(PFNGLVERTEXATTRIBDIVISORPROC, glVertexAttribDivisor) \
    X(PFNGLVERTEXATTRIBIPOINTERPROC, glVertexAttribIPointer) \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer) \
    X(PFNGLINVALIDATEFRAMEBUFFERPROC, glInvalidateFramebuffer) \
    X(PFNGLTEXSTORAGE2DPROC, glTexStorage2D) \
    X(PFNGLTEXSTORAGE3DPROC, glTexStorage3D)

#define RFX_GL_DECLARE(type, name) extern type rfx_p_##name;
RFX_GL_FUNCTIONS(RFX_GL_DECLARE)
#undef RFX_GL_DECLARE

bool rfx_gl_load(void);

#ifdef RFX_GL_IMPL
#include <string.h>
#define RFX_GL_DEFINE(type, name) type rfx_p_##name;
RFX_GL_FUNCTIONS(RFX_GL_DEFINE)
#undef RFX_GL_DEFINE

bool rfx_gl_load(void)
{
    bool loaded = true;
#define RFX_GL_LOAD(type, name) do { \
    SDL_FunctionPointer proc = SDL_GL_GetProcAddress(#name); \
    _Static_assert(sizeof(proc) == sizeof(rfx_p_##name), "GL function pointer size mismatch"); \
    memcpy(&rfx_p_##name, &proc, sizeof(proc)); \
    if (!proc && strcmp(#name, "glTexStorage2D") != 0 && \
        strcmp(#name, "glInvalidateFramebuffer") != 0 && \
        strcmp(#name, "glTexStorage3D") != 0 && \
        strcmp(#name, "glMapBufferRange") != 0 && \
        strcmp(#name, "glUnmapBuffer") != 0 && \
        strcmp(#name, "glGenerateMipmap") != 0 && \
        strcmp(#name, "glRenderbufferStorageMultisample") != 0) loaded = false; \
} while (0);
    RFX_GL_FUNCTIONS(RFX_GL_LOAD)
#undef RFX_GL_LOAD
    return loaded;
}
#endif

#undef RFX_GL_FUNCTIONS
#define glActiveTexture rfx_p_glActiveTexture
#define glAttachShader rfx_p_glAttachShader
#define glBindAttribLocation rfx_p_glBindAttribLocation
#define glBindBuffer rfx_p_glBindBuffer
#define glBindFramebuffer rfx_p_glBindFramebuffer
#define glBindRenderbuffer rfx_p_glBindRenderbuffer
#define glBindVertexArray rfx_p_glBindVertexArray
#define glBlendColor rfx_p_glBlendColor
#define glBlendFuncSeparate rfx_p_glBlendFuncSeparate
#define glBlitFramebuffer rfx_p_glBlitFramebuffer
#define glBufferData rfx_p_glBufferData
#define glBufferSubData rfx_p_glBufferSubData
#define glCheckFramebufferStatus rfx_p_glCheckFramebufferStatus
#define glClearBufferfv rfx_p_glClearBufferfv
#define glCompileShader rfx_p_glCompileShader
#define glCompressedTexImage2D rfx_p_glCompressedTexImage2D
#define glCompressedTexSubImage2D rfx_p_glCompressedTexSubImage2D
#define glCompressedTexSubImage3D rfx_p_glCompressedTexSubImage3D
#define glCreateProgram rfx_p_glCreateProgram
#define glCreateShader rfx_p_glCreateShader
#define glDeleteBuffers rfx_p_glDeleteBuffers
#define glDeleteFramebuffers rfx_p_glDeleteFramebuffers
#define glDeleteProgram rfx_p_glDeleteProgram
#define glDeleteRenderbuffers rfx_p_glDeleteRenderbuffers
#define glDeleteShader rfx_p_glDeleteShader
#define glDeleteVertexArrays rfx_p_glDeleteVertexArrays
#define glDrawArraysInstanced rfx_p_glDrawArraysInstanced
#define glEnableVertexAttribArray rfx_p_glEnableVertexAttribArray
#define glFramebufferRenderbuffer rfx_p_glFramebufferRenderbuffer
#define glFramebufferTexture2D rfx_p_glFramebufferTexture2D
#define glGenBuffers rfx_p_glGenBuffers
#define glGenFramebuffers rfx_p_glGenFramebuffers
#define glGenRenderbuffers rfx_p_glGenRenderbuffers
#define glGenVertexArrays rfx_p_glGenVertexArrays
#define glGetAttribLocation rfx_p_glGetAttribLocation
#define glGetProgramInfoLog rfx_p_glGetProgramInfoLog
#define glGetProgramiv rfx_p_glGetProgramiv
#define glGetShaderInfoLog rfx_p_glGetShaderInfoLog
#define glGetShaderiv rfx_p_glGetShaderiv
#define glGetUniformLocation rfx_p_glGetUniformLocation
#define glLinkProgram rfx_p_glLinkProgram
#define glMapBufferRange rfx_p_glMapBufferRange
#define glUnmapBuffer rfx_p_glUnmapBuffer
#define glRenderbufferStorage rfx_p_glRenderbufferStorage
#define glShaderSource rfx_p_glShaderSource
#define glTexImage3D rfx_p_glTexImage3D
#define glTexSubImage3D rfx_p_glTexSubImage3D
#define glUniform1f rfx_p_glUniform1f
#define glUniform1i rfx_p_glUniform1i
#define glUniform2f rfx_p_glUniform2f
#define glUniform2fv rfx_p_glUniform2fv
#define glUniform3f rfx_p_glUniform3f
#define glUniform3fv rfx_p_glUniform3fv
#define glUniform4f rfx_p_glUniform4f
#define glUniform4fv rfx_p_glUniform4fv
#define glUniformMatrix4fv rfx_p_glUniformMatrix4fv
#define glUseProgram rfx_p_glUseProgram
#define glVertexAttribDivisor rfx_p_glVertexAttribDivisor
#define glVertexAttribIPointer rfx_p_glVertexAttribIPointer
#define glVertexAttribPointer rfx_p_glVertexAttribPointer
#define glTexStorage2D rfx_p_glTexStorage2D
#define glInvalidateFramebuffer rfx_p_glInvalidateFramebuffer
#define glTexStorage3D rfx_p_glTexStorage3D
#define glGenerateMipmap rfx_p_glGenerateMipmap
#define glRenderbufferStorageMultisample rfx_p_glRenderbufferStorageMultisample

#endif /* !__linux__ */

#ifndef GL_MAX_SAMPLES
#define GL_MAX_SAMPLES 0x8D57
#endif
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif
#ifndef GL_LINEAR_MIPMAP_LINEAR
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#endif

#endif /* RFX_GL_H */
