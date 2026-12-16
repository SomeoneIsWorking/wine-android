#version 460
// Draw 0 covers the target's left half in red, draw 1 its right half in green.
layout(location = 0) out vec2 o_texcoord;
layout(location = 1) out vec4 o_color;

const vec2 quad[6] = vec2[6](vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(0.0, 1.0),
                             vec2(1.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 1.0));

void main() {
  vec2 p = quad[gl_VertexIndex];
  float left = float(gl_DrawID) * 0.5;
  gl_Position = vec4(-1.0 + 2.0 * (left + 0.5 * p.x), -1.0 + 2.0 * p.y, 0.0, 1.0);
  o_texcoord = vec2(0.0, 1.0);
  o_color = gl_DrawID == 0 ? vec4(1.0, 0.0, 0.0, 1.0) : vec4(0.0, 1.0, 0.0, 1.0);
}
