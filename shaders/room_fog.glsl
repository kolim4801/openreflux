uniform bool u_has_room_fog;
uniform vec3 u_room_fog_eye, u_room_fog_near, u_room_fog_far;
uniform vec3 u_room_fog_color, u_room_fog_profile;

float room_transmittance(vec3 point) {
    if (!u_has_room_fog) return 1.0;
    vec3 ray = point - u_room_fog_eye;
    vec3 direction = mix(vec3(-1.0), vec3(1.0), greaterThanEqual(ray, vec3(0.0)));
    vec3 inverse = direction / max(abs(ray), vec3(0.00001));
    vec3 crossing_a = u_room_fog_near * inverse;
    vec3 crossing_b = u_room_fog_far * inverse;
    vec3 low = min(crossing_a, crossing_b);
    vec3 high = max(crossing_a, crossing_b);
    float start = max(0.0, max(low.x, max(low.y, low.z)));
    float end = min(1.0, min(high.x, min(high.y, high.z)));
    if (end <= start) return 1.0;

    // Sample the lower and upper parts of a clipped ray to keep floor fog present when looking down.
    vec2 sample_y = u_room_fog_eye.y + ray.y * mix(vec2(start), vec2(end), vec2(0.25, 0.75));
    vec2 density = exp2(-max(sample_y - u_room_fog_profile.x, vec2(0.0)) * u_room_fog_profile.y);
    float optical_depth = length(ray) * (end - start) * (0.5 * (density.x + density.y)) * u_room_fog_profile.z;
    return exp(-optical_depth);
}

vec3 room_atmosphere(vec3 base, vec3 point) {
    float t = room_transmittance(point);
    return mix(u_room_fog_color, base, t);
}
