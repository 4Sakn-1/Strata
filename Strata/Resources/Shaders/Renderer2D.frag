// Renderer2D fragment shader. See Renderer2D.vert.
//
// Colors are premultiplied alpha and blended in gamma space, so an unlit, untinted sprite
// comes out with exactly the colors of its texture.

#version 450
#extension GL_GOOGLE_include_directive : require

#include "SceneData.glsl"

#define MODE_SPRITE 0
#define MODE_CIRCLE 1
#define MODE_TEXT 2

layout(location = 0) in vec4 v_Color;
layout(location = 1) in vec2 v_TexCoord;
layout(location = 2) in vec2 v_LocalPosition;
layout(location = 3) in vec2 v_WorldPosition;
layout(location = 4) in vec4 v_Tangent;
layout(location = 5) flat in vec4 v_Params;

layout(location = 0) out vec4 o_Color;

layout(set = 1, binding = 0) uniform texture2D u_AlbedoTexture;
layout(set = 1, binding = 1) uniform texture2D u_NormalTexture;
layout(set = 1, binding = 2) uniform sampler u_Sampler;

vec3 ComputeLighting(vec3 normal)
{
	vec3 lighting = u_AmbientColor.rgb;
	vec3 position = vec3(v_WorldPosition, 0.0);

	for (int i = 0; i < u_LightCount.x; i++)
	{
		Light light = u_Lights[i];
		int type = int(light.DirectionType.w);

		vec3 toLight;
		float attenuation = 1.0;

		if (type == LIGHT_TYPE_DIRECTIONAL)
		{
			toLight = -light.DirectionType.xyz;
		}
		else
		{
			// A light at the height of the sprites sits on one of the pixels it shines on.
			// From there no direction leads to it, and normalize() would answer with NaN.
			vec3 offset = light.PositionRadius.xyz - position;
			float distanceToLight = length(offset);
			toLight = distanceToLight > 0.0 ? offset / distanceToLight : vec3(0.0);

			// Smooth falloff that reaches exactly zero at the radius, measured in the sprite plane.
			float radius = max(light.PositionRadius.w, 0.0001);
			float distanceRatio = clamp(length(offset.xy) / radius, 0.0, 1.0);
			attenuation = pow(1.0 - distanceRatio * distanceRatio, max(light.ColorFalloff.a, 0.0001));

			if (type == LIGHT_TYPE_SPOT)
			{
				vec2 planarOffset = position.xy - light.PositionRadius.xy;
				float planarDistance = length(planarOffset);
				float cosAngle = planarDistance > 0.0001 ? dot(planarOffset / planarDistance, light.DirectionType.xy) : 1.0;
				attenuation *= smoothstep(light.SpotAngles.y, light.SpotAngles.x, cosAngle);
			}
		}

		float diffuse = max(dot(normal, toLight), 0.0);
		lighting += light.ColorFalloff.rgb * (attenuation * diffuse);
	}

	return lighting;
}

void main()
{
	int mode = int(v_Params.x);
	vec4 color;

	if (mode == MODE_CIRCLE)
	{
		// v_Params.z = thickness (1 = filled disc), v_Params.w = edge fade.
		float distance = 1.0 - length(v_LocalPosition);
		float fade = max(v_Params.w, 0.0001);
		float circle = smoothstep(0.0, fade, distance);
		circle *= 1.0 - smoothstep(v_Params.z, v_Params.z + fade, distance);
		color = v_Color * circle;
	}
	else if (mode == MODE_TEXT)
	{
		// The atlas stores a signed distance field in alpha; 0.5 is the glyph outline.
		float distance = texture(sampler2D(u_AlbedoTexture, u_Sampler), v_TexCoord).a;
		float width = max(fwidth(distance), 0.0001);
		float coverage = smoothstep(0.5 - width, 0.5 + width, distance);
		color = v_Color * coverage;
	}
	else
	{
		color = texture(sampler2D(u_AlbedoTexture, u_Sampler), v_TexCoord) * v_Color;
	}

	if (color.a <= 0.0)
		discard;

	if (v_Params.y > 0.5)
	{
		vec3 normal = vec3(0.0, 0.0, 1.0);
		if (mode == MODE_SPRITE)
		{
			// Normal maps are premultiplied like every other texture, so that one file can be
			// loaded once whatever it is used for. Dividing alpha out gives the direction
			// back; where the map is fully transparent the surface is flat.
			vec4 encodedNormal = texture(sampler2D(u_NormalTexture, u_Sampler), v_TexCoord);
			vec3 tangentNormal = vec3(0.0, 0.0, 1.0);
			if (encodedNormal.a > 0.0)
			{
				// 128 stands for zero, which is how normal maps are written: a flat texel is
				// (128, 128, 255). The shorter "* 2 - 1" would read it as slightly tilted and
				// light every flat surface a little more from one side than from the other.
				vec3 bytes = encodedNormal.rgb / encodedNormal.a * 255.0;
				tangentNormal = max((bytes - 128.0) / 127.0, vec3(-1.0));
			}

			// Tangent space -> world space using the quad's world axes.
			normal = normalize(vec3(v_Tangent.xy * tangentNormal.x + v_Tangent.zw * tangentNormal.y, tangentNormal.z));
		}

		color.rgb *= ComputeLighting(normal);
	}

	o_Color = color;
}
