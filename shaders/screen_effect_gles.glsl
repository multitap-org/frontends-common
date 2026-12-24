// What goes before shaders/screen_effect.frag on OpenGL ES (GLSL ES 1.00,
// also valid in GLES 3 and WebGL 2). The uniforms are screen_effect_vulkan.glsl's.
// highp where there is some, for the same reason as the copy program's
// (gl_context.cpp).
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
uniform sampler2D u_source;
uniform vec4 u_source_rect;
uniform vec4 u_knobs;
uniform vec4 u_flash_color;
varying vec2 v_coord;
