$output v_color0, v_texcoord0

#include <bgfx_shader.sh>

uniform vec4 u_scene; // angle, width, height

vec2 turn(vec2 p, float a) {
    return vec2(cos(a) * p.x - sin(a) * p.y, sin(a) * p.x + cos(a) * p.y);
}

void main() {
    int id = int(gl_VertexID);
    int face = id / 6;
    int i = id - face * 6;
    float side = 1.0 - 2.0 * float(face - face / 2 * 2);
    vec2 corner = vec2(i == 0 || i == 3 || i == 5 ? -1.0 : 1.0, i == 0 || i == 1 || i == 3 ? -1.0 : 1.0);
    v_texcoord0 = corner;
    v_color0 = vec4(0.5 + 0.5 * cos(vec3(0.0, 2.0, 4.0) + vec3_splat(float(face))), 1.0);

    // Cube
    vec3 p = vec3(corner.x * side, corner.y, side);
    if (face >= 4) {
        p = p.yzx;
    } else if (face >= 2) {
        p = p.zxy;
    }
    p.xz = turn(p.xz, -u_scene.x);
    p.yz = turn(p.yz, u_scene.x * 0.6);

    // Cam
    gl_Position = vec4(p.xy * 2.4 * min(u_scene.y, u_scene.z) / u_scene.yz, 0.0, 5.0 - p.z);
}
