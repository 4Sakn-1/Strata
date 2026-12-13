// Copies a texture to the render target. See Blit.vert.

#version 450

layout(location = 0) in vec2 v_TexCoord;

layout(location = 0) out vec4 o_Color;

layout(set = 0, binding = 0) uniform texture2D u_Texture;
layout(set = 0, binding = 1) uniform sampler u_Sampler;

void main()
{
	// The window is opaque: whatever alpha the source holds must not reach the compositor.
	o_Color = vec4(texture(sampler2D(u_Texture, u_Sampler), v_TexCoord).rgb, 1.0);
}
