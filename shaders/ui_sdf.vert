#version 300 es
precision highp float;

// Unit quad positions and UVs; remaining attributes are per instance.
in vec2 a_pos;
in vec2 a_uv;
in vec4 a_rect;       // pixel x, y, width, height; origin at top left
in vec4 a_color;
in vec4 a_params;     // corner radius, border width, glow radius, mode
out vec2 v_uv;
out vec4 v_color;
flat out vec2 v_size;
flat out vec4 v_params;
uniform vec2 u_resolution;

void main() {
    vec2 pixel;
    if (a_params.w == 13.0) {
        float ca = cos(a_params.x), sa = sin(a_params.x);
        vec2 local = (a_pos - 0.5) * a_rect.zw;
        vec2 rot = vec2(local.x * ca - local.y * sa, local.x * sa + local.y * ca);
        pixel = a_rect.xy + 0.5 * a_rect.zw + rot;
    } else {
        pixel = a_rect.xy + a_pos * a_rect.zw;
    }
    vec2 clip = pixel / u_resolution * 2.0 - 1.0;
    gl_Position = vec4(clip.x, -clip.y, 0.0, 1.0);
    if (a_params.w == 10.0) {
        vec2 origin = vec2(mod(a_params.x, 1024.0), floor(a_params.x / 1024.0));
        vec2 extent = vec2(mod(a_params.y, 1024.0), floor(a_params.y / 1024.0));
        v_uv = (origin + a_uv * extent) / a_params.z;
    } else {
        // Bitmap instances carry the 16 x 6 atlas cell in params.xy.
        v_uv = a_params.w == 2.0 ? (a_params.xy + a_uv) / vec2(16.0, 6.0) : a_uv;
    }
    v_color = a_color;
    v_size = a_rect.zw;
    v_params = a_params;
}
