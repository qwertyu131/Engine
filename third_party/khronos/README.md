# Khronos headers for OpenGL ES

Copied without a change from `upstream/emscripten/system/include` of the pinned Emscripten SDK (`docs/web.md`), so the native
build and the web build of `engine/rhi/gles` use the same files. Only `engine/rhi/gles/GlesProcs.h` includes them. The
functions are loaded at run time; there is no loader library.

| File | Licence |
|---|---|
| `GLES3/gl32.h`, `GLES2/gl2ext.h` | MIT, text in the file |
| `KHR/khrplatform.h` | MIT, text in the file |
| `GLES3/gl3platform.h`, `GLES2/gl2platform.h` | Apache-2.0, `LICENSE-APACHE-2.0.txt` |
