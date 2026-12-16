#version 450
// Outputs named like DXVK's HUD text shader; a full-target triangle with constant outputs.
layout(location = 0) out vec2 o_texcoord;
layout(location = 1) out vec4 o_color;

void main() {
  vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
  o_texcoord = vec2(0.25, 0.5);
  o_color = vec4(0.2, 0.4, 0.6, 0.8);
}
