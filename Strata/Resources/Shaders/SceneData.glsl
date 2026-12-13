// Per-scene constants shared by the Renderer2D shaders.
// Must match SceneData in Strata/Renderer/Renderer2D.cpp.

#define MAX_LIGHTS 32

#define LIGHT_TYPE_POINT 0
#define LIGHT_TYPE_SPOT 1
#define LIGHT_TYPE_DIRECTIONAL 2

struct Light
{
	vec4 PositionRadius;  // xyz = world position (z = height above the sprite plane), w = radius
	vec4 ColorFalloff;    // rgb = color * intensity, a = falloff exponent
	vec4 DirectionType;   // xyz = direction the light travels in, w = light type
	vec4 SpotAngles;      // x = cos(inner half angle), y = cos(outer half angle)
};

layout(set = 0, binding = 0) uniform SceneData
{
	mat4 u_ViewProjection;
	vec4 u_AmbientColor;  // rgb
	ivec4 u_LightCount;   // x = number of lights in use
	Light u_Lights[MAX_LIGHTS];
};
