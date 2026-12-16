#version 450
// Inputs named like the vertex outputs.
layout(location = 0) in vec2 o_texcoord;
layout(location = 1) in vec4 o_color;
layout(location = 0) out vec4 frag_color;

void main() {
  frag_color = vec4(o_color.rg, o_texcoord);
}
