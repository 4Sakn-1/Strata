// The triangles of Dear ImGui, in pixels from the top left corner of what it draws.

#version 450

layout(location = 0) in vec2 a_Position;
layout(location = 1) in vec2 a_TexCoord;
layout(location = 2) in vec4 a_Color;

// Maps pixels to clip space, whose y points up.
layout(set = 0, binding = 0) uniform Transform
{
	vec2 Scale;
	vec2 Translation;
} u_Transform;

layout(location = 0) out vec2 v_TexCoord;
layout(location = 1) out vec4 v_Color;

void main()
{
	v_TexCoord = a_TexCoord;
	// ImGui's colors have straight alpha; the pipeline blends premultiplied colors.
	v_Color = vec4(a_Color.rgb * a_Color.a, a_Color.a);
	gl_Position = vec4(a_Position * u_Transform.Scale + u_Transform.Translation, 0.0, 1.0);
}
