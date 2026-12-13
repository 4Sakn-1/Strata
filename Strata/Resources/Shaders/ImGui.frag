// Colors the triangles of Dear ImGui. See ImGui.vert.

#version 450

layout(location = 0) in vec2 v_TexCoord;
layout(location = 1) in vec4 v_Color;

layout(location = 0) out vec4 o_Color;

// Premultiplied, like every texture of the engine.
layout(set = 1, binding = 0) uniform texture2D u_Texture;
layout(set = 1, binding = 1) uniform sampler u_Sampler;

void main()
{
	o_Color = v_Color * texture(sampler2D(u_Texture, u_Sampler), v_TexCoord);
}
