#version 450
// Inputs named differently from the vertex outputs, as in DXVK's HUD text shader.
layout(location = 0) in vec2 v_texcoord;
layout(location = 1) in vec4 v_color;
layout(location = 0) out vec4 o_color;

void main() {
  o_color = vec4(v_color.rg, v_texcoord);
}
