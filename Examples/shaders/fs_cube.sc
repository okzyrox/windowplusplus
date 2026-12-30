$input v_color0, v_texcoord0

#include <bgfx_shader.sh>

void main() {
    float edge = max(abs(v_texcoord0.x), abs(v_texcoord0.y));
    gl_FragColor = vec4(v_color0.rgb, smoothstep(0.85, 0.85 + fwidth(edge), edge));
}
