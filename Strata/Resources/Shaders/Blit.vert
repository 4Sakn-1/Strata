// Full-screen triangle used to copy an off-screen framebuffer to the window.

#version 450

layout(location = 0) out vec2 v_TexCoord;

void main()
{
	// Vertices 0, 1, 2 -> (0,0), (2,0), (0,2): one triangle that covers the whole viewport.
	v_TexCoord = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
	gl_Position = vec4(v_TexCoord.x * 2.0 - 1.0, 1.0 - v_TexCoord.y * 2.0, 0.0, 1.0);
}
