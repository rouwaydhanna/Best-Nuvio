// Bridge between the TV's GLES2 and the Mac's OpenGL.
//
// It exists so the UI can be seen on the computer instead of waiting for the
// package, send and install cycle on the TV at every layout tweak. What runs
// on the Mac is the SAME drawing code; only how the functions are named and
// the shader dialect change. The TV remains the final word — color, scale and
// performance only count when measured there.
#ifndef NV_GL_COMPAT_H
#define NV_GL_COMPAT_H

#ifdef __APPLE__
  #define GL_SILENCE_DEPRECATION 1
  #include <OpenGL/gl.h>
  #include <OpenGL/glext.h>
  // Framebuffer objects are core in GLES2 and an extension in the Mac's OpenGL 2.1.
  #define glGenFramebuffers        glGenFramebuffersEXT
  #define glBindFramebuffer        glBindFramebufferEXT
  #define glFramebufferTexture2D   glFramebufferTexture2DEXT
  #define glCheckFramebufferStatus glCheckFramebufferStatusEXT
  #define glDeleteFramebuffers     glDeleteFramebuffersEXT
  #define glGenerateMipmap         glGenerateMipmapEXT
  #define GL_FRAMEBUFFER           GL_FRAMEBUFFER_EXT
  #define GL_COLOR_ATTACHMENT0     GL_COLOR_ATTACHMENT0_EXT
  #define GL_FRAMEBUFFER_COMPLETE  GL_FRAMEBUFFER_COMPLETE_EXT
  // GLSL 1.20 has no precision qualifiers; declaring them breaks
  // compilation, so they become nothing.
  #define NV_GLSL_PREFIXO \
    "#version 120\n" \
    "#define lowp\n#define mediump\n#define highp\n"
#else
  #include <GLES2/gl2.h>
  #define NV_GLSL_PREFIXO "precision mediump float;\n"
#endif

#endif
