// What goes before shaders/vhs.frag on OpenGL ES (screen_effect_gles.glsl).
// The uniforms are vhs_vulkan.glsl's.
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
uniform sampler2D u_source;
uniform vec4 u_source_rect;
uniform vec4 u_grid;
uniform vec4 u_tape;
uniform vec4 u_beam;
uniform vec4 u_fault;
uniform vec4 u_tear;
uniform vec4 u_strip_y;
uniform vec4 u_strip_height;
varying vec2 v_coord;
