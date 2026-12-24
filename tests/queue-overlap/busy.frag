#version 450
layout(location = 0) out vec4 colour;
void main() {
    vec2 z = gl_FragCoord.xy * 0.001;
    for (int i = 0; i < 40; i++) z = vec2(z.x * z.x - z.y * z.y, 2.0 * z.x * z.y) * 0.5 + gl_FragCoord.yx * 0.0003;
    colour = vec4(z, 0.0, 1.0);
}
