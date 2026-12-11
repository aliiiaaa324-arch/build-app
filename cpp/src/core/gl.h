// OpenGL ES 3.0 / OpenGL 3.3 core subset. iOS links OpenGLES directly; desktop loads the entry points at runtime.
#pragma once
#include <cstddef>
#include <cstdint>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#if defined(__APPLE__) && TARGET_OS_IOS
#define NL_GLES 1
#if NL_METAL   // GL ES 3 on Metal (MetalANGLE.framework)
#include <MetalANGLE/GLES3/gl3.h>
#include <MetalANGLE/GLES2/gl2ext.h>
#else
#include <OpenGLES/ES3/gl.h>
#include <OpenGLES/ES3/glext.h>
#endif
namespace nl { inline bool glLoad() { return true; } }
#elif defined(__ANDROID__)
#define NL_GLES 1   // Android: OpenGL ES 3.0+ linked directly (libGLESv3)
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
namespace nl { inline bool glLoad() { return true; } }
#else
#define NL_GLES 0
typedef unsigned int GLenum;
typedef unsigned char GLboolean;
typedef unsigned int GLbitfield;
typedef int GLint;
typedef int GLsizei;
typedef unsigned int GLuint;
typedef float GLfloat;
typedef char GLchar;
typedef unsigned char GLubyte;
typedef ptrdiff_t GLsizeiptr;
typedef ptrdiff_t GLintptr;

#define GL_FALSE 0
#define GL_TRUE 1
#define GL_NONE 0
#define GL_ZERO 0
#define GL_ONE 1
#define GL_TRIANGLES 0x0004
#define GL_LINES 0x0001
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_FRONT 0x0404
#define GL_BACK 0x0405
#define GL_CW 0x0900
#define GL_CCW 0x0901
#define GL_CULL_FACE 0x0B44
#define GL_DEPTH_TEST 0x0B71
#define GL_BLEND 0x0BE2
#define GL_SCISSOR_TEST 0x0C11
#define GL_POLYGON_OFFSET_FILL 0x8037
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_PACK_ALIGNMENT 0x0D05
#define GL_TEXTURE_2D 0x0DE1
#define GL_UNSIGNED_BYTE 0x1401
#define GL_UNSIGNED_SHORT 0x1403
#define GL_UNSIGNED_INT 0x1405
#define GL_FLOAT 0x1406
#define GL_HALF_FLOAT 0x140B
#define GL_DEPTH_COMPONENT 0x1902
#define GL_RED 0x1903
#define GL_RGB 0x1907
#define GL_RGBA 0x1908
#define GL_VENDOR 0x1F00
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_REPEAT 0x2901
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_LESS 0x0201
#define GL_LEQUAL 0x0203
#define GL_ALWAYS 0x0207
#define GL_DEPTH_BUFFER_BIT 0x00000100
#define GL_COLOR_BUFFER_BIT 0x00004000
#define GL_TEXTURE0 0x84C0
#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_STATIC_DRAW 0x88E4
#define GL_DYNAMIC_DRAW 0x88E8
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INFO_LOG_LENGTH 0x8B84
#define GL_FRAMEBUFFER 0x8D40
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_RENDERBUFFER 0x8D41
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_RGBA16F 0x881A
#define GL_RGB16F 0x881B
#define GL_R16F 0x822D
#define GL_R8 0x8229
#define GL_RG16F 0x822F
#define GL_RG 0x8227
#define GL_DEPTH_COMPONENT24 0x81A6
#define GL_DEPTH_COMPONENT32F 0x8CAC
#define GL_TEXTURE_COMPARE_MODE 0x884C
#define GL_TEXTURE_COMPARE_FUNC 0x884D
#define GL_COMPARE_REF_TO_TEXTURE 0x884E
#define GL_SRGB8_ALPHA8 0x8C43
#define GL_RGBA8 0x8058
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#define GL_MAX_TEXTURE_SIZE 0x0D33
#define GL_MULTISAMPLE 0x809D

#define NL_GL_FUNCS(X) \
    X(const GLubyte*, glGetString, (GLenum)) \
    X(GLenum, glGetError, (void)) \
    X(void, glGetIntegerv, (GLenum, GLint*)) \
    X(void, glFinish, (void)) \
    X(void, glViewport, (GLint, GLint, GLsizei, GLsizei)) \
    X(void, glScissor, (GLint, GLint, GLsizei, GLsizei)) \
    X(void, glClear, (GLbitfield)) \
    X(void, glClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, glClearDepth, (double)) \
    X(void, glEnable, (GLenum)) \
    X(void, glDisable, (GLenum)) \
    X(void, glDepthFunc, (GLenum)) \
    X(void, glDepthMask, (GLboolean)) \
    X(void, glColorMask, (GLboolean, GLboolean, GLboolean, GLboolean)) \
    X(void, glCullFace, (GLenum)) \
    X(void, glFrontFace, (GLenum)) \
    X(void, glBlendFunc, (GLenum, GLenum)) \
    X(void, glPolygonOffset, (GLfloat, GLfloat)) \
    X(void, glPixelStorei, (GLenum, GLint)) \
    X(void, glReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*)) \
    X(GLuint, glCreateShader, (GLenum)) \
    X(void, glShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*)) \
    X(void, glCompileShader, (GLuint)) \
    X(void, glGetShaderiv, (GLuint, GLenum, GLint*)) \
    X(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) \
    X(void, glDeleteShader, (GLuint)) \
    X(GLuint, glCreateProgram, (void)) \
    X(void, glAttachShader, (GLuint, GLuint)) \
    X(void, glBindAttribLocation, (GLuint, GLuint, const GLchar*)) \
    X(void, glLinkProgram, (GLuint)) \
    X(void, glGetProgramiv, (GLuint, GLenum, GLint*)) \
    X(void, glGetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) \
    X(void, glUseProgram, (GLuint)) \
    X(GLint, glGetUniformLocation, (GLuint, const GLchar*)) \
    X(void, glUniform1i, (GLint, GLint)) \
    X(void, glUniform1f, (GLint, GLfloat)) \
    X(void, glUniform2f, (GLint, GLfloat, GLfloat)) \
    X(void, glUniform3f, (GLint, GLfloat, GLfloat, GLfloat)) \
    X(void, glUniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, glUniform3fv, (GLint, GLsizei, const GLfloat*)) \
    X(void, glUniform4fv, (GLint, GLsizei, const GLfloat*)) \
    X(void, glUniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat*)) \
    X(void, glGenBuffers, (GLsizei, GLuint*)) \
    X(void, glDeleteBuffers, (GLsizei, const GLuint*)) \
    X(void, glBindBuffer, (GLenum, GLuint)) \
    X(void, glBufferData, (GLenum, GLsizeiptr, const void*, GLenum)) \
    X(void, glBufferSubData, (GLenum, GLintptr, GLsizeiptr, const void*)) \
    X(void, glGenVertexArrays, (GLsizei, GLuint*)) \
    X(void, glDeleteVertexArrays, (GLsizei, const GLuint*)) \
    X(void, glBindVertexArray, (GLuint)) \
    X(void, glEnableVertexAttribArray, (GLuint)) \
    X(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)) \
    X(void, glVertexAttribIPointer, (GLuint, GLint, GLenum, GLsizei, const void*)) \
    X(void, glVertexAttribDivisor, (GLuint, GLuint)) \
    X(void, glVertexAttrib4f, (GLuint, GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, glDrawArrays, (GLenum, GLint, GLsizei)) \
    X(void, glDrawElements, (GLenum, GLsizei, GLenum, const void*)) \
    X(void, glDrawElementsInstanced, (GLenum, GLsizei, GLenum, const void*, GLsizei)) \
    X(void, glGenTextures, (GLsizei, GLuint*)) \
    X(void, glDeleteTextures, (GLsizei, const GLuint*)) \
    X(void, glBindTexture, (GLenum, GLuint)) \
    X(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)) \
    X(void, glTexParameteri, (GLenum, GLenum, GLint)) \
    X(void, glTexParameterf, (GLenum, GLenum, GLfloat)) \
    X(void, glGenerateMipmap, (GLenum)) \
    X(void, glActiveTexture, (GLenum)) \
    X(void, glGenFramebuffers, (GLsizei, GLuint*)) \
    X(void, glDeleteFramebuffers, (GLsizei, const GLuint*)) \
    X(void, glBindFramebuffer, (GLenum, GLuint)) \
    X(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
    X(GLenum, glCheckFramebufferStatus, (GLenum)) \
    X(void, glGenRenderbuffers, (GLsizei, GLuint*)) \
    X(void, glDeleteRenderbuffers, (GLsizei, const GLuint*)) \
    X(void, glBindRenderbuffer, (GLenum, GLuint)) \
    X(void, glRenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei)) \
    X(void, glFramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint)) \
    X(void, glDrawBuffers, (GLsizei, const GLenum*)) \
    X(void, glBlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum))

#define NL_GL_DECLARE(ret, name, args) extern ret(*nl_##name) args;
NL_GL_FUNCS(NL_GL_DECLARE)
#undef NL_GL_DECLARE

#define glGetString nl_glGetString
#define glGetError nl_glGetError
#define glGetIntegerv nl_glGetIntegerv
#define glFinish nl_glFinish
#define glViewport nl_glViewport
#define glScissor nl_glScissor
#define glClear nl_glClear
#define glClearColor nl_glClearColor
#define glClearDepth nl_glClearDepth
#define glEnable nl_glEnable
#define glDisable nl_glDisable
#define glDepthFunc nl_glDepthFunc
#define glDepthMask nl_glDepthMask
#define glColorMask nl_glColorMask
#define glCullFace nl_glCullFace
#define glFrontFace nl_glFrontFace
#define glBlendFunc nl_glBlendFunc
#define glPolygonOffset nl_glPolygonOffset
#define glPixelStorei nl_glPixelStorei
#define glReadPixels nl_glReadPixels
#define glCreateShader nl_glCreateShader
#define glShaderSource nl_glShaderSource
#define glCompileShader nl_glCompileShader
#define glGetShaderiv nl_glGetShaderiv
#define glGetShaderInfoLog nl_glGetShaderInfoLog
#define glDeleteShader nl_glDeleteShader
#define glCreateProgram nl_glCreateProgram
#define glAttachShader nl_glAttachShader
#define glBindAttribLocation nl_glBindAttribLocation
#define glLinkProgram nl_glLinkProgram
#define glGetProgramiv nl_glGetProgramiv
#define glGetProgramInfoLog nl_glGetProgramInfoLog
#define glUseProgram nl_glUseProgram
#define glGetUniformLocation nl_glGetUniformLocation
#define glUniform1i nl_glUniform1i
#define glUniform1f nl_glUniform1f
#define glUniform2f nl_glUniform2f
#define glUniform3f nl_glUniform3f
#define glUniform4f nl_glUniform4f
#define glUniform3fv nl_glUniform3fv
#define glUniform4fv nl_glUniform4fv
#define glUniformMatrix4fv nl_glUniformMatrix4fv
#define glGenBuffers nl_glGenBuffers
#define glDeleteBuffers nl_glDeleteBuffers
#define glBindBuffer nl_glBindBuffer
#define glBufferData nl_glBufferData
#define glBufferSubData nl_glBufferSubData
#define glGenVertexArrays nl_glGenVertexArrays
#define glDeleteVertexArrays nl_glDeleteVertexArrays
#define glBindVertexArray nl_glBindVertexArray
#define glEnableVertexAttribArray nl_glEnableVertexAttribArray
#define glVertexAttribPointer nl_glVertexAttribPointer
#define glVertexAttribIPointer nl_glVertexAttribIPointer
#define glVertexAttribDivisor nl_glVertexAttribDivisor
#define glVertexAttrib4f nl_glVertexAttrib4f
#define glDrawArrays nl_glDrawArrays
#define glDrawElements nl_glDrawElements
#define glDrawElementsInstanced nl_glDrawElementsInstanced
#define glGenTextures nl_glGenTextures
#define glDeleteTextures nl_glDeleteTextures
#define glBindTexture nl_glBindTexture
#define glTexImage2D nl_glTexImage2D
#define glTexParameteri nl_glTexParameteri
#define glTexParameterf nl_glTexParameterf
#define glGenerateMipmap nl_glGenerateMipmap
#define glActiveTexture nl_glActiveTexture
#define glGenFramebuffers nl_glGenFramebuffers
#define glDeleteFramebuffers nl_glDeleteFramebuffers
#define glBindFramebuffer nl_glBindFramebuffer
#define glFramebufferTexture2D nl_glFramebufferTexture2D
#define glCheckFramebufferStatus nl_glCheckFramebufferStatus
#define glGenRenderbuffers nl_glGenRenderbuffers
#define glDeleteRenderbuffers nl_glDeleteRenderbuffers
#define glBindRenderbuffer nl_glBindRenderbuffer
#define glRenderbufferStorage nl_glRenderbufferStorage
#define glFramebufferRenderbuffer nl_glFramebufferRenderbuffer
#define glDrawBuffers nl_glDrawBuffers
#define glBlitFramebuffer nl_glBlitFramebuffer

namespace nl {
/// Resolve every entry point through `getProc` (e.g. glXGetProcAddressARB). Returns false if one is missing.
bool glLoadWith(void* (*getProc)(const char*));
}
#endif
