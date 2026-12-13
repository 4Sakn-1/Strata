#pragma once

#include <Strata/Scene/Components.h>

namespace Strata {

	/// What the editor calls the components that entities can have besides the ones every
	/// entity has: the titles of their sections and the names of the steps of the history
	/// that add, change and remove them.
	template<typename T>
	inline constexpr const char* ComponentTitle = nullptr;
	template<>
	inline constexpr const char* ComponentTitle<TransformComponent> = "Transform";
	template<>
	inline constexpr const char* ComponentTitle<SpriteRendererComponent> = "Sprite Renderer";
	template<>
	inline constexpr const char* ComponentTitle<CircleRendererComponent> = "Circle Renderer";
	template<>
	inline constexpr const char* ComponentTitle<TextComponent> = "Text";
	template<>
	inline constexpr const char* ComponentTitle<CameraComponent> = "Camera";
	template<>
	inline constexpr const char* ComponentTitle<Light2DComponent> = "Light";
	template<>
	inline constexpr const char* ComponentTitle<Rigidbody2DComponent> = "Rigidbody";
	template<>
	inline constexpr const char* ComponentTitle<BoxCollider2DComponent> = "Box Collider";
	template<>
	inline constexpr const char* ComponentTitle<CircleCollider2DComponent> = "Circle Collider";
	template<>
	inline constexpr const char* ComponentTitle<CapsuleCollider2DComponent> = "Capsule Collider";
	template<>
	inline constexpr const char* ComponentTitle<AudioSourceComponent> = "Audio Source";
	template<>
	inline constexpr const char* ComponentTitle<AudioListenerComponent> = "Audio Listener";
	template<>
	inline constexpr const char* ComponentTitle<ScriptComponent> = "Script";

	// Every component that the editor adds has a title.
	static_assert([]<typename... C>(ComponentGroup<C...>) { return ((ComponentTitle<C> != nullptr) && ...); }(OptionalComponents()));

}
