#version 300 es
precision highp float;

in vec2 a_pos;
in vec2 a_uv;
out vec2 v_uv;
out vec3 v_room_pos;
uniform bool u_place_in_room;
uniform mat4 u_world_quad, u_sprite_world;

void main() {
    v_uv = a_uv;
    vec4 point = vec4(a_pos, 0.0, 1.0);
    gl_Position = u_place_in_room ? u_world_quad * point : point;
    v_room_pos = u_place_in_room ? (u_sprite_world * point).xyz : vec3(0.0);
}
