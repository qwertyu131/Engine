#pragma once
// The OpenGL ES functions of the backend, loaded through GlesContext::proc() (plan F10 Task 7). No loader library: the types
// come from the Khronos headers in third_party/khronos, the same files as Emscripten's. No other file includes a GL header.
#include "GlesContext.h"

#define GL_GLES_PROTOTYPES 0
#include <GLES3/gl32.h>
#include <GLES2/gl2ext.h>

namespace eng::rhi::gles {

// Every function here is in OpenGL ES 3.0 and in WebGL2.
#define ENG_GLES_PROCS(X)                                                                                                    \
    X(ActiveTexture, ACTIVETEXTURE)                                                                                          \
    X(AttachShader, ATTACHSHADER)                                                                                            \
    X(BeginQuery, BEGINQUERY)                                                                                                \
    X(BindBuffer, BINDBUFFER)                                                                                                \
    X(BindBufferRange, BINDBUFFERRANGE)                                                                                      \
    X(BindFramebuffer, BINDFRAMEBUFFER)                                                                                      \
    X(BindRenderbuffer, BINDRENDERBUFFER)                                                                                    \
    X(BindSampler, BINDSAMPLER)                                                                                              \
    X(BindTexture, BINDTEXTURE)                                                                                              \
    X(BindVertexArray, BINDVERTEXARRAY)                                                                                      \
    X(BlendEquation, BLENDEQUATION)                                                                                          \
    X(BlendFuncSeparate, BLENDFUNCSEPARATE)                                                                                  \
    X(BlitFramebuffer, BLITFRAMEBUFFER)                                                                                      \
    X(BufferData, BUFFERDATA)                                                                                                \
    X(BufferSubData, BUFFERSUBDATA)                                                                                          \
    X(CheckFramebufferStatus, CHECKFRAMEBUFFERSTATUS)                                                                        \
    X(ClearBufferfi, CLEARBUFFERFI)                                                                                          \
    X(ClearBufferfv, CLEARBUFFERFV)                                                                                          \
    X(ClearBufferiv, CLEARBUFFERIV)                                                                                          \
    X(ClearBufferuiv, CLEARBUFFERUIV)                                                                                        \
    X(ColorMask, COLORMASK)                                                                                                  \
    X(CompileShader, COMPILESHADER)                                                                                          \
    X(CompressedTexSubImage2D, COMPRESSEDTEXSUBIMAGE2D)                                                                      \
    X(CreateProgram, CREATEPROGRAM)                                                                                          \
    X(CreateShader, CREATESHADER)                                                                                            \
    X(CullFace, CULLFACE)                                                                                                    \
    X(DeleteBuffers, DELETEBUFFERS)                                                                                          \
    X(DeleteFramebuffers, DELETEFRAMEBUFFERS)                                                                                \
    X(DeleteProgram, DELETEPROGRAM)                                                                                          \
    X(DeleteQueries, DELETEQUERIES)                                                                                          \
    X(DeleteRenderbuffers, DELETERENDERBUFFERS)                                                                              \
    X(DeleteSamplers, DELETESAMPLERS)                                                                                        \
    X(DeleteShader, DELETESHADER)                                                                                            \
    X(DeleteTextures, DELETETEXTURES)                                                                                        \
    X(DeleteVertexArrays, DELETEVERTEXARRAYS)                                                                                \
    X(DepthFunc, DEPTHFUNC)                                                                                                  \
    X(DepthMask, DEPTHMASK)                                                                                                  \
    X(DepthRangef, DEPTHRANGEF)                                                                                              \
    X(Disable, DISABLE)                                                                                                      \
    X(DrawArraysInstanced, DRAWARRAYSINSTANCED)                                                                              \
    X(DrawBuffers, DRAWBUFFERS)                                                                                              \
    X(DrawElementsInstanced, DRAWELEMENTSINSTANCED)                                                                          \
    X(Enable, ENABLE)                                                                                                        \
    X(EnableVertexAttribArray, ENABLEVERTEXATTRIBARRAY)                                                                      \
    X(EndQuery, ENDQUERY)                                                                                                    \
    X(Finish, FINISH)                                                                                                        \
    X(Flush, FLUSH)                                                                                                          \
    X(FramebufferRenderbuffer, FRAMEBUFFERRENDERBUFFER)                                                                      \
    X(FramebufferTexture2D, FRAMEBUFFERTEXTURE2D)                                                                            \
    X(FrontFace, FRONTFACE)                                                                                                  \
    X(GenBuffers, GENBUFFERS)                                                                                                \
    X(GenFramebuffers, GENFRAMEBUFFERS)                                                                                      \
    X(GenQueries, GENQUERIES)                                                                                                \
    X(GenRenderbuffers, GENRENDERBUFFERS)                                                                                    \
    X(GenSamplers, GENSAMPLERS)                                                                                              \
    X(GenTextures, GENTEXTURES)                                                                                              \
    X(GenVertexArrays, GENVERTEXARRAYS)                                                                                      \
    X(GenerateMipmap, GENERATEMIPMAP)                                                                                        \
    X(GetActiveUniformBlockiv, GETACTIVEUNIFORMBLOCKIV)                                                                      \
    X(GetError, GETERROR)                                                                                                    \
    X(GetFloatv, GETFLOATV)                                                                                                  \
    X(GetFramebufferAttachmentParameteriv, GETFRAMEBUFFERATTACHMENTPARAMETERIV)                                              \
    X(GetIntegerv, GETINTEGERV)                                                                                              \
    X(GetInternalformativ, GETINTERNALFORMATIV)                                                                              \
    X(GetProgramInfoLog, GETPROGRAMINFOLOG)                                                                                  \
    X(GetProgramiv, GETPROGRAMIV)                                                                                            \
    X(GetQueryObjectuiv, GETQUERYOBJECTUIV)                                                                                  \
    X(GetQueryiv, GETQUERYIV)                                                                                                \
    X(GetShaderInfoLog, GETSHADERINFOLOG)                                                                                    \
    X(GetShaderiv, GETSHADERIV)                                                                                              \
    X(GetString, GETSTRING)                                                                                                  \
    X(GetStringi, GETSTRINGI)                                                                                                \
    X(GetUniformBlockIndex, GETUNIFORMBLOCKINDEX)                                                                            \
    X(GetUniformLocation, GETUNIFORMLOCATION)                                                                                \
    X(InvalidateFramebuffer, INVALIDATEFRAMEBUFFER)                                                                          \
    X(LinkProgram, LINKPROGRAM)                                                                                              \
    X(PixelStorei, PIXELSTOREI)                                                                                              \
    X(ReadBuffer, READBUFFER)                                                                                                \
    X(ReadPixels, READPIXELS)                                                                                                \
    X(RenderbufferStorageMultisample, RENDERBUFFERSTORAGEMULTISAMPLE)                                                        \
    X(SamplerParameterf, SAMPLERPARAMETERF)                                                                                  \
    X(SamplerParameteri, SAMPLERPARAMETERI)                                                                                  \
    X(Scissor, SCISSOR)                                                                                                      \
    X(ShaderSource, SHADERSOURCE)                                                                                            \
    X(TexParameteri, TEXPARAMETERI)                                                                                          \
    X(TexStorage2D, TEXSTORAGE2D)                                                                                            \
    X(TexSubImage2D, TEXSUBIMAGE2D)                                                                                          \
    X(Uniform1i, UNIFORM1I)                                                                                                  \
    X(UniformBlockBinding, UNIFORMBLOCKBINDING)                                                                              \
    X(UseProgram, USEPROGRAM)                                                                                                \
    X(VertexAttribDivisor, VERTEXATTRIBDIVISOR)                                                                              \
    X(VertexAttribIPointer, VERTEXATTRIBIPOINTER)                                                                            \
    X(VertexAttribPointer, VERTEXATTRIBPOINTER)                                                                              \
    X(Viewport, VIEWPORT)

struct GlesProcs {
#define ENG_GLES_MEMBER(name, type) PFNGL##type##PROC name = nullptr;
    ENG_GLES_PROCS(ENG_GLES_MEMBER)
#undef ENG_GLES_MEMBER
    // OpenGL ES 3.2 (GlesContext::version()); null below it.
    PFNGLDISPATCHCOMPUTEPROC DispatchCompute = nullptr;
    PFNGLMEMORYBARRIERPROC MemoryBarrier = nullptr;
    // Extensions; null where the context does not have them.
    PFNGLDEBUGMESSAGECALLBACKKHRPROC DebugMessageCallback = nullptr; // GL_KHR_debug
    PFNGLOBJECTLABELKHRPROC ObjectLabel = nullptr;
    PFNGLGETGRAPHICSRESETSTATUSKHRPROC GetGraphicsResetStatus = nullptr; // GL_KHR_robustness
    PFNGLGETQUERYOBJECTUI64VEXTPROC GetQueryObjectui64v = nullptr;       // GL_EXT_disjoint_timer_query
    // GL_EXT_multisampled_render_to_texture (plan F11 Task 11): both or none.
    PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC RenderbufferStorageMultisampleEXT = nullptr;
    PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC FramebufferTexture2DMultisampleEXT = nullptr;
};

// Error{3} that names the first function which is missing.
Result<GlesProcs> loadProcs(const GlesContext& context);

} // namespace eng::rhi::gles
