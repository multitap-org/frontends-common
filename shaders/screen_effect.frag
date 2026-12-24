// screen_effect_params.h's pass: the picture with the effect's knobs (all at
// rest: the picture as it is).
// Only the body: tools/screen_effect_spirv.sh puts screen_effect_vulkan.glsl
// or screen_effect_gles.glsl before it, so both APIs draw the same.
// Run it after a change here.

void main()
{
    // Zoom around the picture's center (never out: it would sample outside it).
    vec2 coord = (v_coord - 0.5) / u_knobs.x + 0.5;
    coord = clamp(coord, 0.0, 1.0);
    vec3 color = texture2D(u_source, u_source_rect.xy + coord * u_source_rect.zw).rgb;
    float luma = dot(color, vec3(0.299, 0.587, 0.114));
    color = mix(color, vec3(luma), u_knobs.y);
    color = mix(color, u_flash_color.rgb, u_knobs.z);
    // Bars closing from the top and the bottom (a shutter).
    float edge = min(v_coord.y, 1.0 - v_coord.y);
    if (edge < u_knobs.w)
    {
        color = vec3(0.0);
    }
    gl_FragColor = vec4(color, 1.0);
}
