#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Physics/PhysicsSettings.h"
#include "Strata/Scene/Components.h"
#include "Strata/Scene/Entity.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <vector>

namespace Strata {

	class Scene;

	/// What a ContactEvent2D reports.
	enum class ContactEventType
	{
		CollisionBegin = 0, ///< Two colliders started touching.
		CollisionEnd,       ///< Two colliders stopped touching.
		TriggerBegin,       ///< A collider entered a trigger.
		TriggerEnd          ///< A collider left a trigger.
	};

	/// Two entities whose colliders started or stopped touching in a physics step.
	///
	/// Contacts are counted per pair of entities: while any collider of one touches any
	/// collider of the other, they touch. A collision and a trigger between the same two
	/// entities are reported apart. An entity that is destroyed or deactivated, or loses its
	/// colliders, ends its contacts in the next step, so the entities of an end event may no
	/// longer exist: Entity::IsValid says so.
	struct ContactEvent2D
	{
		ContactEventType Type = ContactEventType::CollisionBegin;
		/// The entities with the colliders. In trigger events, A has the trigger.
		Entity ColliderA;
		Entity ColliderB;
		/// The entities with the bodies the colliders are part of: the nearest entity at or
		/// above each collider with a Rigidbody2DComponent, or the collider's own entity when
		/// there is none.
		Entity BodyA;
		Entity BodyB;
		/// Where a collision began, and the direction from A to B there. Zero in the other
		/// events.
		glm::vec2 Point = { 0.0f, 0.0f };
		glm::vec2 Normal = { 0.0f, 0.0f };
	};

	/// Where a ray hit a collider; see PhysicsWorld2D::RayCast.
	struct RayCastHit2D
	{
		Entity Collider;
		/// The entity with the body the collider is part of, as in ContactEvent2D.
		Entity Body;
		glm::vec2 Point = { 0.0f, 0.0f };
		/// The direction straight out of the surface that was hit.
		glm::vec2 Normal = { 0.0f, 0.0f };
		/// How far the ray went before it hit, in units.
		float Distance = 0.0f;
	};

	/// The physics of a running scene: its bodies and colliders (Rigidbody2DComponent,
	/// BoxCollider2DComponent and the other colliders), simulated by Box2D in steps of a fixed
	/// length. Scene::OnRuntimeStart makes one, and Scene::OnUpdateRuntime runs its steps.
	///
	/// The components are what counts. Every step begins by taking on what was changed in
	/// them since the last: bodies and colliders are made for new components and taken away
	/// with removed ones and with entities that are destroyed or deactivated, a transform that
	/// was changed puts its body there, and so on. A kinematic body travels there within the
	/// step, at the velocity that takes it there, so that it pushes and carries what it
	/// touches, and then has the velocity of its component again; a move further than
	/// MaxSpeed goes in a step puts it there at once. After the step the transforms of the
	/// bodies that moved, with rotations within half a turn either way, and the velocities in
	/// their Rigidbody2DComponent say where they went. Queries see the world as it was after the
	/// last step.
	///
	/// One unit is a meter for the physics, which works best with things between a tenth of a
	/// unit and ten units across. Nothing moves faster than MaxSpeed. Bodies are left out while
	/// they are further than WorldLimit from the origin, and so are colliders that reach
	/// further than that from their body. Values that are not finite are not used, and values
	/// far beyond any that make sense are limited (MaterialLimit, GravityLimit,
	/// VelocityChangeLimit), which keeps the sums of the simulation within what floats hold.
	class PhysicsWorld2D
	{
	public:
		/// How far from the origin bodies can be, in units. Further out, floats are coarser
		/// than the tolerances of the simulation.
		static constexpr float WorldLimit = 100000.0f;
		/// How far from the origin queries, and the points forces act at, can be, in units.
		static constexpr float QueryLimit = 1000000.0f;
		/// The smallest a collider can be across, in units: smaller ones collide with nothing.
		static constexpr float MinimumColliderSize = 0.001f;
		/// The fastest a body moves, in units per second.
		static constexpr float MaxSpeed = 400.0f;
		/// The largest density, friction and restitution of a collider: larger values count
		/// as this.
		static constexpr float MaterialLimit = 10000.0f;
		/// The largest part of gravity either way, and the largest gravity scale of a body.
		static constexpr float GravityLimit = 10000.0f;
		/// The most one force or impulse changes the velocity of a body, in units or radians
		/// per second. Stronger ones are weakened to this, keeping their direction.
		static constexpr float VelocityChangeLimit = 1000000.0f;
		/// The least a dynamic body weighs, in mass units.
		static constexpr float MinimumMass = 1.0e-6f;
		/// How many physics worlds can exist at once.
		static constexpr uint32_t MaxWorlds = 128;

		/// Makes the physics of @p scene, which has to outlive it, and takes on its entities.
		/// Settings out of range are a mistake of the caller; the defaults are used instead.
		/// Returns null and logs an error when there are MaxWorlds physics worlds already.
		static Scope<PhysicsWorld2D> Create(Scene& scene, const PhysicsSettings& settings = {});
		~PhysicsWorld2D();

		PhysicsWorld2D(const PhysicsWorld2D&) = delete;
		PhysicsWorld2D& operator=(const PhysicsWorld2D&) = delete;

		/// Takes on what changed in the scene, simulates GetFixedTimestep seconds and writes
		/// the outcome back into the scene. Its contacts are then in GetContactEvents.
		void Step();

		/// How long a step is, in seconds.
		float GetFixedTimestep() const;
		/// How many steps have been run.
		uint64_t GetStepCount() const;
		/// The settings the world runs with: those it was made with, the defaults in place of values
		/// out of range, and gravity limited to GravityLimit as SetGravity last changed it.
		const PhysicsSettings& GetSettings() const;

		/// The gravity the world uses, each part limited to GravityLimit.
		const glm::vec2& GetGravity() const;
		/// Changes gravity, which has to be finite, and wakes every body: what sleeps would
		/// not notice otherwise.
		void SetGravity(const glm::vec2& gravity);

		/// The contacts that began and ended in the last step, ends before beginnings.
		const std::vector<ContactEvent2D>& GetContactEvents() const;

		/// How many bodies there are: one for every active entity with a Rigidbody2DComponent,
		/// and one for every active entity with colliders and no such entity above it, as far
		/// as they are within WorldLimit.
		size_t GetBodyCount() const;
		/// How many colliders there are. Colliders that cannot be simulated, as those of no
		/// size, do not count.
		size_t GetColliderCount() const;

		/// The functions below act on the body of an entity with a Rigidbody2DComponent: that
		/// has to be an entity of the scene. They take on the changes of the entity first, so
		/// that they act on a body made in the same frame. They do nothing for an entity that
		/// is not active, and only dynamic bodies are moved by them. Their values have to be
		/// finite, and their points within QueryLimit of the origin.
		///
		/// A force pushes for the next step, and has to be applied again before every step
		/// for as long as it is meant to push. @p force is in mass units times units per
		/// second squared, and applied at the center of mass. Like the other pushes below, it
		/// changes a velocity by at most VelocityChangeLimit.
		void ApplyForce(Entity entity, const glm::vec2& force);
		/// Like ApplyForce, applied at a point of the world: off the center of mass, it also
		/// turns the body.
		void ApplyForceAtPoint(Entity entity, const glm::vec2& force, const glm::vec2& point);
		/// An impulse changes the velocity at once, as a kick does, by @p impulse divided by
		/// the mass. The new velocity is in the Rigidbody2DComponent on return.
		void ApplyImpulse(Entity entity, const glm::vec2& impulse);
		/// Like ApplyImpulse, applied at a point of the world: off the center of mass, it also
		/// changes the angular velocity.
		void ApplyImpulseAtPoint(Entity entity, const glm::vec2& impulse, const glm::vec2& point);
		/// Turns the body counter-clockwise during the next step.
		void ApplyTorque(Entity entity, float torque);
		/// Changes the angular velocity at once.
		void ApplyAngularImpulse(Entity entity, float impulse);
		/// The mass of a dynamic body: what its colliders weigh, at least MinimumMass, and 1
		/// when they weigh nothing. 0 for the other bodies and for an entity that is not active.
		float GetMass(Entity entity);

		/// The queries below find the colliders that are in one of the @p layers; the masks of
		/// the colliders play no part. Triggers are found only with @p includeTriggers.
		/// Colliders whose entities were destroyed or deactivated since the last step, or lost
		/// the collider, are not found. The values of a query have to be finite, and its
		/// points and sizes within QueryLimit of the origin.
		///
		/// Finds the first collider in the way of a ray from @p origin to @p origin +
		/// @p translation, which can be of any length. A ray that starts inside a collider does
		/// not find it, and a ray of no length finds nothing.
		std::optional<RayCastHit2D> RayCast(const glm::vec2& origin, const glm::vec2& translation, uint32_t layers = AllCollisionLayers, bool includeTriggers = false);
		/// Finds the entities with colliders that contain a point, each once and in no
		/// particular order.
		std::vector<Entity> OverlapPoint(const glm::vec2& point, uint32_t layers = AllCollisionLayers, bool includeTriggers = false);
		/// Finds the entities with colliders that touch a circle.
		std::vector<Entity> OverlapCircle(const glm::vec2& center, float radius, uint32_t layers = AllCollisionLayers, bool includeTriggers = false);
		/// Finds the entities with colliders that touch a box of @p size, turned
		/// counter-clockwise by @p rotation radians around its center.
		std::vector<Entity> OverlapBox(const glm::vec2& center, const glm::vec2& size, float rotation = 0.0f, uint32_t layers = AllCollisionLayers, bool includeTriggers = false);
	private:
		struct Data;

		explicit PhysicsWorld2D(Scope<Data> data);
	private:
		Scope<Data> m_Data;
	};

}
