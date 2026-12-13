// Renderer2D vertex shader: every 2D primitive (sprite, circle, text glyph, line) is a quad
// that goes through this one shader so they can be sorted and batched together.

#version 450
#extension GL_GOOGLE_include_directive : require

#include "SceneData.glsl"

layout(location = 0) in vec3 a_Position;       // world space
layout(location = 1) in vec4 a_Color;          // premultiplied tint
layout(location = 2) in vec2 a_TexCoord;
layout(location = 3) in vec2 a_LocalPosition;  // -1..1 across the quad, used by circles
layout(location = 4) in vec4 a_Tangent;        // xy = world tangent, zw = world bitangent
layout(location = 5) in vec4 a_Params;         // x = mode, y = lit, z/w = mode parameters

layout(location = 0) out vec4 v_Color;
layout(location = 1) out vec2 v_TexCoord;
layout(location = 2) out vec2 v_LocalPosition;
layout(location = 3) out vec2 v_WorldPosition;
layout(location = 4) out vec4 v_Tangent;
layout(location = 5) flat out vec4 v_Params;

void main()
{
	v_Color = a_Color;
	v_TexCoord = a_TexCoord;
	v_LocalPosition = a_LocalPosition;
	v_WorldPosition = a_Position.xy;
	v_Tangent = a_Tangent;
	v_Params = a_Params;

	// Depth only decides draw order, which is resolved on the CPU. Flattening it here means
	// nothing is ever clipped for being "too near" or "too far".
	vec4 position = u_ViewProjection * vec4(a_Position, 1.0);
	gl_Position = vec4(position.xy, 0.0, position.w);
}
