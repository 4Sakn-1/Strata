#include "stpch.h"
#include "Strata/Physics/PhysicsWorld2D.h"

#include "Strata/Core/Assert.h"
#include "Strata/Scene/Scene.h"

#include <box2d/box2d.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Strata {

	static_assert(PhysicsWorld2D::MaxWorlds == B2_MAX_WORLDS);

	namespace {

		// Every shape lies within twice the world limit of the origin. Rays are cut to a box
		// well outside of that, where they cannot start inside a shape.
		constexpr double c_RayBound = 4.0 * PhysicsWorld2D::WorldLimit;
		// Box2D computes the mass of a box from its corners as floats hold them, and needs the
		// area to come out above zero. A turned box so thin for its size that rounding could
		// take more than a few percent off its area collides with nothing.
		constexpr double c_AreaPrecision = 1.0e-5;
		// How much the frame the shapes of a body are made in may change before they are made
		// again: changes this small come from rounding.
		constexpr float c_ShapeFrameTolerance = 1.0e-5f;
		// The filter bit of queries. Every shape collides with it, whatever its mask, so that
		// queries ask for layers alone.
		constexpr uint64_t c_QueryBit = uint64_t(1) << 32;
		// What a dynamic body whose colliders weigh nothing weighs: without mass, it would not
		// fall. The inertia is that of a disk one unit across.
		constexpr float c_FallbackMass = 1.0f;
		constexpr float c_FallbackInertia = 0.125f;
		// Box2D keeps bodies from turning by more than an eighth of a turn in a part of a step,
		// at most 25,000 radians per second with the largest settings. Faster angular
		// velocities are cut to this before it sees them, which keeps its sums within floats.
		constexpr float c_AngularSpeedBound = 100000.0f;

		enum class ColliderKind : uint8_t
		{
			Box = 0,
			Circle,
			Capsule
		};

		template<typename Collider>
		constexpr ColliderKind KindOf()
		{
			if constexpr (std::is_same_v<Collider, BoxCollider2DComponent>)
				return ColliderKind::Box;
			else if constexpr (std::is_same_v<Collider, CircleCollider2DComponent>)
				return ColliderKind::Circle;
			else
			{
				static_assert(std::is_same_v<Collider, CapsuleCollider2DComponent>);
				return ColliderKind::Capsule;
			}
		}

		bool HasCollider(Entity entity, ColliderKind kind)
		{
			switch (kind)
			{
				case ColliderKind::Box: return entity.HasComponent<BoxCollider2DComponent>();
				case ColliderKind::Circle: return entity.HasComponent<CircleCollider2DComponent>();
				case ColliderKind::Capsule: return entity.HasComponent<CapsuleCollider2DComponent>();
			}
			ST_CORE_ASSERT(false, "Unknown collider kind {0}", (int)kind);
			return false;
		}

		// The part of a transform the physics sees: where the X and Y axes of an entity and
		// its origin go. Depth plays no part.
		struct Affine2D
		{
			glm::vec2 X = { 1.0f, 0.0f };
			glm::vec2 Y = { 0.0f, 1.0f };
			glm::vec2 Origin = { 0.0f, 0.0f };

			static Affine2D FromTransform(const TransformComponent& transform)
			{
				// As TransformComponent::GetTransform does, so that physics and rendering agree.
				const float cosine = std::cos(transform.Rotation);
				const float sine = std::sin(transform.Rotation);
				Affine2D result;
				result.X = { cosine * transform.Scale.x, sine * transform.Scale.x };
				result.Y = { -sine * transform.Scale.y, cosine * transform.Scale.y };
				result.Origin = { transform.Translation.x, transform.Translation.y };
				return result;
			}

			glm::vec2 ApplyToVector(const glm::vec2& vector) const
			{
				return X * vector.x + Y * vector.y;
			}

			glm::vec2 ApplyToPoint(const glm::vec2& point) const
			{
				return Origin + ApplyToVector(point);
			}

			Affine2D operator*(const Affine2D& other) const
			{
				Affine2D result;
				result.X = ApplyToVector(other.X);
				result.Y = ApplyToVector(other.Y);
				result.Origin = ApplyToPoint(other.Origin);
				return result;
			}
		};

		bool IsFinite(const glm::vec2& value)
		{
			return std::isfinite(value.x) && std::isfinite(value.y);
		}

		bool IsFinite(const glm::dvec2& value)
		{
			return std::isfinite(value.x) && std::isfinite(value.y);
		}

		bool IsFinite(const Affine2D& value)
		{
			return IsFinite(value.X) && IsFinite(value.Y) && IsFinite(value.Origin);
		}

		bool IsWithinQueryLimit(const glm::vec2& point)
		{
			return IsFinite(point) && std::abs(point.x) <= PhysicsWorld2D::QueryLimit && std::abs(point.y) <= PhysicsWorld2D::QueryLimit;
		}

		// Changes are found by comparing with what was used last. Values that are not a number
		// would never compare equal, and would make everything they are part of anew every step.
		bool Same(float a, float b)
		{
			return a == b || (std::isnan(a) && std::isnan(b));
		}

		bool Same(const glm::vec2& a, const glm::vec2& b)
		{
			return Same(a.x, b.x) && Same(a.y, b.y);
		}

		bool Same(const Affine2D& a, const Affine2D& b)
		{
			return Same(a.X, b.X) && Same(a.Y, b.Y) && Same(a.Origin, b.Origin);
		}

		template<typename Collider>
		bool SameColliderMembers(const Collider& a, const Collider& b)
		{
			return Same(a.Offset, b.Offset) && Same(a.Density, b.Density) && Same(a.Friction, b.Friction) && Same(a.Restitution, b.Restitution)
				&& a.IsTrigger == b.IsTrigger && a.CollisionLayers == b.CollisionLayers && a.CollisionMask == b.CollisionMask;
		}

		bool Same(const BoxCollider2DComponent& a, const BoxCollider2DComponent& b)
		{
			return SameColliderMembers(a, b) && Same(a.Size, b.Size);
		}

		bool Same(const CircleCollider2DComponent& a, const CircleCollider2DComponent& b)
		{
			return SameColliderMembers(a, b) && Same(a.Radius, b.Radius);
		}

		bool Same(const CapsuleCollider2DComponent& a, const CapsuleCollider2DComponent& b)
		{
			return SameColliderMembers(a, b) && Same(a.Size, b.Size);
		}

		bool Same(b2Vec2 a, b2Vec2 b)
		{
			return a.x == b.x && a.y == b.y;
		}

		bool Same(b2Rot a, b2Rot b)
		{
			return a.c == b.c && a.s == b.s;
		}

		double Cross(const glm::dvec2& a, const glm::dvec2& b)
		{
			return a.x * b.y - a.y * b.x;
		}

		// Clamps each part of a vector to a limit either way.
		glm::vec2 LimitParts(const glm::vec2& vector, float limit)
		{
			return glm::clamp(vector, glm::vec2(-limit), glm::vec2(limit));
		}

		// Shortens a vector that is longer than a limit, keeping its direction.
		glm::vec2 LimitLength(const glm::vec2& vector, float limit)
		{
			const glm::dvec2 precise(vector);
			const double length = glm::length(precise);
			return length > limit ? glm::vec2(precise * ((double)limit / length)) : vector;
		}

		float LimitMaterial(float value)
		{
			return value > 0.0f ? std::min(value, PhysicsWorld2D::MaterialLimit) : 0.0f;
		}

		// The float nearest to a double, the largest float for one larger than that.
		float ToFloat(double value)
		{
			constexpr double largest = std::numeric_limits<float>::max();
			return (float)std::clamp(value, -largest, largest);
		}

		b2Vec2 ToBox2D(const glm::vec2& vector)
		{
			return { vector.x, vector.y };
		}

		glm::vec2 FromBox2D(b2Vec2 vector)
		{
			return { vector.x, vector.y };
		}

		// The direction of a vector, also of one whose length a float cannot hold. Returns
		// false for a vector without one: of no length, or not finite.
		bool GetDirection(const glm::vec2& vector, glm::vec2& direction)
		{
			if (!IsFinite(vector))
				return false;
			const glm::dvec2 precise(vector);
			const double length = glm::length(precise);
			if (!(length > 0.0))
				return false;
			direction = glm::vec2(precise / length);
			return true;
		}

		// Which way an entity faces for Box2D: along its X axis, or along its Y axis turned
		// back by a quarter turn when the X axis has no length. The shapes of a mirrored entity
		// come out mirrored in the frame of its body.
		b2Rot GetFacing(const Affine2D& world)
		{
			glm::vec2 direction;
			if (!GetDirection(world.X, direction) && !GetDirection({ world.Y.y, -world.Y.x }, direction))
				return b2Rot_identity;
			return { direction.x, direction.y };
		}

		// Where the body of an entity with this world transform goes. Returns false when it
		// cannot be simulated: the transform is not finite, or it is beyond the world limit.
		bool GetPose(const Affine2D& world, b2Vec2& position, b2Rot& rotation)
		{
			if (!IsFinite(world) || std::abs(world.Origin.x) > PhysicsWorld2D::WorldLimit || std::abs(world.Origin.y) > PhysicsWorld2D::WorldLimit)
				return false;
			position = ToBox2D(world.Origin);
			rotation = GetFacing(world);
			return true;
		}

		glm::vec2 Unrotate(b2Rot rotation, const glm::vec2& vector)
		{
			return { rotation.c * vector.x + rotation.s * vector.y, -rotation.s * vector.x + rotation.c * vector.y };
		}

		// Takes directions in the space of a body's entity to the frame of the body, in which
		// Box2D keeps its shapes: what is left of the transform once the rotation of the body
		// is taken out of it, its scale.
		glm::mat2 GetShapeFrame(const Affine2D& world, b2Rot rotation)
		{
			return glm::mat2(Unrotate(rotation, world.X), Unrotate(rotation, world.Y));
		}

		bool NearlySame(const glm::mat2& a, const glm::mat2& b)
		{
			float scale = 0.0f;
			float difference = 0.0f;
			for (int column = 0; column < 2; column++)
				for (int row = 0; row < 2; row++)
				{
					scale = std::max({ scale, std::abs(a[column][row]), std::abs(b[column][row]) });
					difference = std::max(difference, std::abs(a[column][row] - b[column][row]));
				}
			return difference <= c_ShapeFrameTolerance * scale;
		}

		b2BodyType ToBodyType(RigidbodyType type)
		{
			switch (type)
			{
				case RigidbodyType::Static: return b2_staticBody;
				case RigidbodyType::Kinematic: return b2_kinematicBody;
				case RigidbodyType::Dynamic: return b2_dynamicBody;
			}
			ST_CORE_ASSERT(false, "Unknown body type {0}", (int)type);
			return b2_staticBody;
		}

		// Box2D asks shapes to stay within reach of their body.
		bool IsWithinReach(const glm::vec2& point, float radius)
		{
			return std::abs(point.x) + radius <= PhysicsWorld2D::WorldLimit && std::abs(point.y) + radius <= PhysicsWorld2D::WorldLimit;
		}

		// Whether Box2D can use a polygon: its corners go counter-clockwise around a convex
		// shape, and its area comes out clearly above zero however Box2D rounds its sums. The
		// sums here are in doubles, which hold them far more precisely than the floats Box2D
		// uses.
		bool IsUsablePolygon(const b2Polygon& polygon)
		{
			const auto corner = [&polygon](int index)
			{
				const b2Vec2 vertex = polygon.vertices[index % polygon.count];
				return glm::dvec2(vertex.x, vertex.y);
			};

			for (int index = 0; index < polygon.count; index++)
			{
				const glm::dvec2 side = corner(index + 1) - corner(index);
				const glm::dvec2 next = corner(index + 2) - corner(index + 1);
				if (!(Cross(side, next) > 0.0))
					return false;
			}

			// Box2D adds up triangles from the first corner, and rounding takes from each.
			double area = 0.0;
			double scale = 0.0;
			for (int index = 1; index < polygon.count - 1; index++)
			{
				const glm::dvec2 a = corner(index) - corner(0);
				const glm::dvec2 b = corner(index + 1) - corner(0);
				area += 0.5 * Cross(a, b);
				scale += 0.5 * (std::abs(a.x * b.y) + std::abs(a.y * b.x));
			}
			return area > 4.0 * std::numeric_limits<float>::epsilon() && area >= c_AreaPrecision * scale;
		}

		template<typename Collider>
		bool HasFiniteMembers(const Collider& collider)
		{
			return IsFinite(collider.Offset) && std::isfinite(collider.Density) && std::isfinite(collider.Friction) && std::isfinite(collider.Restitution);
		}

		template<typename Collider>
		b2ShapeDef MakeShapeDefinition(const Collider& collider)
		{
			b2ShapeDef definition = b2DefaultShapeDef();
			// Triggers weigh nothing: they only tell what enters them.
			definition.density = collider.IsTrigger ? 0.0f : LimitMaterial(collider.Density);
			definition.material.friction = LimitMaterial(collider.Friction);
			definition.material.restitution = LimitMaterial(collider.Restitution);
			definition.filter.categoryBits = collider.CollisionLayers;
			definition.filter.maskBits = collider.CollisionMask | c_QueryBit;
			definition.isSensor = collider.IsTrigger;
			definition.enableSensorEvents = true;
			definition.enableContactEvents = true;
			// The mass of a body is updated once, after all of its changes.
			definition.updateBodyMass = false;
			return definition;
		}

		// The shapes below are made in the frame of their body, @p toBody taking the space of
		// the collider's entity there. They return a null id for a collider that collides with
		// nothing: one that is too small, too large or not finite.
		b2ShapeId CreateBoxShape(b2BodyId body, const b2ShapeDef& definition, const BoxCollider2DComponent& box, const Affine2D& toBody)
		{
			if (!(box.Size.x > 0.0f && box.Size.y > 0.0f))
				return b2_nullShapeId;

			const glm::vec2 center = toBody.ApplyToPoint(box.Offset);
			glm::vec2 halfX = toBody.X * (0.5f * box.Size.x);
			glm::vec2 halfY = toBody.Y * (0.5f * box.Size.y);
			if (!IsFinite(center) || !IsFinite(halfX) || !IsFinite(halfY))
				return b2_nullShapeId;

			// The corners go counter-clockwise, so the axes of a mirrored box change places.
			const double cross = Cross(glm::dvec2(halfX), glm::dvec2(halfY));
			if (cross < 0.0)
				std::swap(halfX, halfY);

			// The distances between opposite sides: under a sheared parent, a box is a
			// parallelogram.
			const double width = 2.0 * std::abs(cross) / glm::length(glm::dvec2(halfY));
			const double height = 2.0 * std::abs(cross) / glm::length(glm::dvec2(halfX));
			if (!(width >= PhysicsWorld2D::MinimumColliderSize && height >= PhysicsWorld2D::MinimumColliderSize))
				return b2_nullShapeId;

			const glm::vec2 corners[4] = { center - halfX - halfY, center + halfX - halfY, center + halfX + halfY, center - halfX + halfY };
			b2Polygon polygon = {};
			polygon.count = 4;
			for (int index = 0; index < 4; index++)
			{
				// Each side runs from one corner to the next, with the outside to its right.
				const glm::vec2& corner = corners[index];
				const glm::vec2& next = corners[(index + 1) % 4];
				glm::vec2 normal;
				if (!IsWithinReach(corner, 0.0f) || !GetDirection({ next.y - corner.y, corner.x - next.x }, normal))
					return b2_nullShapeId;
				polygon.vertices[index] = ToBox2D(corner);
				polygon.normals[index] = ToBox2D(normal);
			}
			polygon.centroid = ToBox2D(center);
			polygon.radius = 0.0f;
			if (!IsUsablePolygon(polygon))
				return b2_nullShapeId;
			return b2CreatePolygonShape(body, &definition, &polygon);
		}

		b2ShapeId CreateCircleShape(b2BodyId body, const b2ShapeDef& definition, const CircleCollider2DComponent& circle, const Affine2D& toBody)
		{
			if (!(circle.Radius > 0.0f))
				return b2_nullShapeId;

			const glm::vec2 center = toBody.ApplyToPoint(circle.Offset);
			// A circle cannot be stretched: it takes the larger scale.
			const float radius = circle.Radius * std::max(glm::length(toBody.X), glm::length(toBody.Y));
			if (!IsFinite(center) || !std::isfinite(radius) || !(2.0f * radius >= PhysicsWorld2D::MinimumColliderSize) || !IsWithinReach(center, radius))
				return b2_nullShapeId;

			b2Circle shape = {};
			shape.center = ToBox2D(center);
			shape.radius = radius;
			return b2CreateCircleShape(body, &definition, &shape);
		}

		b2ShapeId CreateCapsuleShape(b2BodyId body, const b2ShapeDef& definition, const CapsuleCollider2DComponent& capsule, const Affine2D& toBody)
		{
			if (!(capsule.Size.x > 0.0f && capsule.Size.y > 0.0f))
				return b2_nullShapeId;

			const glm::vec2 center = toBody.ApplyToPoint(capsule.Offset);
			const glm::vec2 halfX = toBody.X * (0.5f * capsule.Size.x);
			const glm::vec2 halfY = toBody.Y * (0.5f * capsule.Size.y);
			const float lengthX = glm::length(halfX);
			const float lengthY = glm::length(halfY);
			if (!IsFinite(center) || !std::isfinite(lengthX) || !std::isfinite(lengthY) || !(2.0f * std::min(lengthX, lengthY) >= PhysicsWorld2D::MinimumColliderSize))
				return b2_nullShapeId;

			// The longer axis runs between the centers of the rounded ends, the shorter one is
			// their diameter.
			const bool alongX = lengthX >= lengthY;
			const float radius = alongX ? lengthY : lengthX;
			const glm::vec2 axis = alongX ? halfX / lengthX : halfY / lengthY;
			const float reach = (alongX ? lengthX : lengthY) - radius;
			const b2Vec2 center1 = ToBox2D(center - axis * reach);
			const b2Vec2 center2 = ToBox2D(center + axis * reach);
			if (!IsWithinReach(FromBox2D(center1), radius) || !IsWithinReach(FromBox2D(center2), radius))
				return b2_nullShapeId;

			// Box2D wants the ends of a capsule apart. One hardly longer than it is wide is a circle.
			const float slop = 2.0f * B2_LINEAR_SLOP;
			if (b2DistanceSquared(center1, center2) <= slop * slop)
			{
				b2Circle circle = {};
				circle.center = ToBox2D(center);
				circle.radius = radius;
				return b2CreateCircleShape(body, &definition, &circle);
			}

			b2Capsule shape = {};
			shape.center1 = center1;
			shape.center2 = center2;
			shape.radius = radius;
			return b2CreateCapsuleShape(body, &definition, &shape);
		}

		template<typename Collider>
		b2ShapeId CreateShape(b2BodyId body, const Collider& collider, const Affine2D& toBody)
		{
			if (!HasFiniteMembers(collider))
				return b2_nullShapeId;

			const b2ShapeDef definition = MakeShapeDefinition(collider);
			if constexpr (KindOf<Collider>() == ColliderKind::Box)
				return CreateBoxShape(body, definition, collider, toBody);
			else if constexpr (KindOf<Collider>() == ColliderKind::Circle)
				return CreateCircleShape(body, definition, collider, toBody);
			else
				return CreateCapsuleShape(body, definition, collider, toBody);
		}

		// Cuts a ray to the part within a box around the origin. @p first and @p last are the
		// fractions of the ray where that part starts and ends. Returns false when the ray
		// misses the box.
		bool ClipRay(const glm::dvec2& origin, const glm::dvec2& translation, double bound, double& first, double& last)
		{
			first = 0.0;
			last = 1.0;
			for (int axis = 0; axis < 2; axis++)
			{
				if (translation[axis] == 0.0)
				{
					if (std::abs(origin[axis]) > bound)
						return false;
					continue;
				}
				double enter = (-bound - origin[axis]) / translation[axis];
				double leave = (bound - origin[axis]) / translation[axis];
				if (enter > leave)
					std::swap(enter, leave);
				first = std::max(first, enter);
				last = std::min(last, leave);
				if (first > last)
					return false;
			}
			return true;
		}

		// How much of a push to give a body: all of it, unless that would change a velocity
		// by more than the limit. @p change is how much all of it would.
		double GetPushScale(double change)
		{
			return change > PhysicsWorld2D::VelocityChangeLimit ? PhysicsWorld2D::VelocityChangeLimit / change : 1.0;
		}

		int OnBox2DAssert(const char* condition, const char* fileName, int lineNumber)
		{
			ST_CORE_CRITICAL("Box2D found '{0}' to be false ({1}:{2})", condition, fileName, lineNumber);
			Log::Flush();
			// Box2D cannot go on safely: it breaks into the debugger, or ends the program.
			return 1;
		}

		void OnBox2DLog(const char* message)
		{
			// Box2D ends its messages with a line break of their own.
			std::string_view text(message);
			while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
				text.remove_suffix(1);
			ST_CORE_WARN("Box2D: {0}", text);
		}

		// Where an entity is, worked out once in every pass and kept for the entities below.
		struct Placement
		{
			Affine2D World;
			// From the space of the entity to that of the entity with its body.
			Affine2D Relative;
			// The nearest entity at or above with a Rigidbody2DComponent; no entity when there
			// is none.
			Entity Body;
			uint32_t Depth = 0;
			bool Active = true;
		};

		struct ShapeKey
		{
			Entity Collider;
			ColliderKind Kind = ColliderKind::Box;

			bool operator==(const ShapeKey&) const = default;
		};

		struct BodyRecord
		{
			Entity Owner;
			b2BodyId Id = b2_nullBodyId;
			// Made for an entity with colliders and no body above: static, with no component
			// to follow.
			bool Implicit = false;
			// What the body was last given from its Rigidbody2DComponent.
			Rigidbody2DComponent Applied;
			// Where the body was last put or written back to. When the transforms say
			// otherwise, the entity was moved and the body follows.
			Affine2D World;
			b2Vec2 Position = b2Vec2_zero;
			b2Rot Rotation = b2Rot_identity;
			// Takes directions in the space of the entity to the frame of the body, which the
			// shapes are made in, and counts its changes for the shapes to be made again.
			glm::mat2 ShapeFrame = glm::mat2(1.0f);
			uint32_t ShapeVersion = 0;
			// The colliders that are part of the body, and how many of them Box2D has a shape for.
			std::vector<ShapeKey> Shapes;
			uint32_t LiveShapes = 0;
			// The nearest entity above with a body: when its transform is written back, so is
			// this one's.
			Entity ParentBody;
			uint32_t Depth = 0;
			uint64_t Seen = 0;
			uint64_t Written = 0;
			uint64_t BoundsNoted = 0;
			// What is left to do once the changes of a pass are made.
			bool Listed = false;
			bool MassChanged = false;
			bool WakeAround = false;
			// The entity was moved, and the body is yet to follow (see PlaceBody).
			bool PoseChanged = false;
			// A kinematic body that travels to where its entity was moved in the next step,
			// with a velocity that is not that of its component (see FinishTargets).
			bool Targeted = false;
		};

		template<typename Collider>
		struct ShapeRecord
		{
			// Null for a collider that collides with nothing.
			b2ShapeId Id = b2_nullShapeId;
			Entity Body;
			uint32_t BodyVersion = 0;
			Collider Applied;
			Affine2D Relative;
			uint64_t Seen = 0;
		};

		template<typename Collider>
		using ShapeMap = std::unordered_map<Entity, ShapeRecord<Collider>>;

		struct ShapeOwner
		{
			Entity Collider;
			Entity Body;
			ColliderKind Kind = ColliderKind::Box;
			bool IsTrigger = false;
		};

		// Two shapes that touch, by their stored ids: in either order for collisions, the
		// trigger first for triggers.
		struct ShapePair
		{
			uint64_t First = 0;
			uint64_t Second = 0;
			bool Trigger = false;

			bool operator==(const ShapePair&) const = default;
		};

		// Two entities whose colliders touch: the same in either order for collisions, the
		// trigger first for triggers.
		struct EntityPair
		{
			Entity First;
			Entity Second;
			bool Trigger = false;

			bool operator==(const EntityPair& other) const
			{
				if (Trigger != other.Trigger)
					return false;
				if (First == other.First && Second == other.Second)
					return true;
				return !Trigger && First == other.Second && Second == other.First;
			}
		};

		size_t CombineHashes(size_t seed, size_t value)
		{
			return seed ^ (value + size_t(0x9E3779B97F4A7C15ull) + (seed << 6) + (seed >> 2));
		}

		struct PairHash
		{
			size_t operator()(const ShapePair& pair) const
			{
				const size_t hash = CombineHashes(std::hash<uint64_t>()(pair.First), std::hash<uint64_t>()(pair.Second));
				return CombineHashes(hash, pair.Trigger ? 1 : 0);
			}

			size_t operator()(const EntityPair& pair) const
			{
				size_t first = std::hash<Entity>()(pair.First);
				size_t second = std::hash<Entity>()(pair.Second);
				// As equal pairs of colliding entities, both orders hash alike.
				if (!pair.Trigger && second < first)
					std::swap(first, second);
				return CombineHashes(CombineHashes(first, second), pair.Trigger ? 1 : 0);
			}
		};

		ShapePair MakeCollisionPair(b2ShapeId a, b2ShapeId b)
		{
			const uint64_t first = b2StoreShapeId(a);
			const uint64_t second = b2StoreShapeId(b);
			return { std::min(first, second), std::max(first, second), false };
		}

		ShapePair MakeTriggerPair(b2ShapeId trigger, b2ShapeId visitor)
		{
			return { b2StoreShapeId(trigger), b2StoreShapeId(visitor), true };
		}

		// Two entities whose colliders touch. They touch while any pair of their colliders does.
		struct Touch
		{
			// The entities, A and B as they began touching.
			ContactEvent2D Event;
			uint32_t Count = 0;
			// How many pairs touched before the step that last changed the count, and which
			// step that was.
			uint32_t CountBefore = 0;
			uint64_t Step = 0;
			// The contact through which they began touching, for where they did.
			b2ContactId FirstContact = b2_nullContactId;
		};

	}

	struct PhysicsWorld2D::Data
	{
		struct RayQuery
		{
			Data* World = nullptr;
			bool IncludeTriggers = false;
			bool Found = false;
			float Fraction = 0.0f;
			RayCastHit2D Hit;
		};

		struct OverlapQuery
		{
			Data* World = nullptr;
			bool IncludeTriggers = false;
			std::vector<Entity> Found;
			std::unordered_set<Entity> Known;
		};

		Data(Scene& scene, const PhysicsSettings& settings, b2WorldId world)
			: SimulatedScene(scene), Settings(settings), FixedTimestep(1.0f / (float)settings.StepsPerSecond), WorldId(world)
		{
		}

		const Placement& GetPlacement(Entity entity);

		template<typename Collider>
		ShapeMap<Collider>& GetShapes();
		template<typename Function>
		void VisitShapes(ColliderKind kind, Function&& function);

		void SyncAll();
		void SyncSubtree(Entity root);
		BodyRecord* SyncBody(Entity entity);
		BodyRecord* SyncImplicitBody(Entity entity, const Placement& placement);
		BodyRecord* FindSyncedBody(Entity entity);
		BodyRecord& CreateBody(Entity entity, const Affine2D& world, b2Vec2 position, b2Rot rotation, const Rigidbody2DComponent* component);
		void MoveBody(BodyRecord& body, const Affine2D& world, b2Vec2 position, b2Rot rotation);
		void PlaceBody(BodyRecord& body);
		void RestoreVelocity(const BodyRecord& body);
		void FinishTargets();
		void UpdateShapeFrame(BodyRecord& body);
		void ApplyProperties(BodyRecord& body, const Rigidbody2DComponent& component);
		void DestroyBody(Entity entity);
		void SweepBodies();

		template<typename Collider>
		void SyncColliders();
		void SyncCollidersOf(Entity entity, BodyRecord& body);
		template<typename Collider>
		void SyncShape(Entity entity, const Collider& collider, const Affine2D& relative, BodyRecord& body);
		template<typename Collider>
		void DestroyShape(ShapeMap<Collider>& shapes, typename ShapeMap<Collider>::iterator shape);
		void DestroyShape(const ShapeKey& key);
		bool IsSeen(const ShapeKey& key);
		template<typename Collider>
		void SweepShapes();

		void ListChange(BodyRecord& body);
		void NoteBounds(BodyRecord& body);
		void FinishChanges();
		void UpdateMass(BodyRecord& body);

		void WriteBack();
		bool ParentWasWritten(const BodyRecord& body) const;
		void WriteTransform(BodyRecord& body, b2Vec2 position, b2Rot rotation, bool moved);
		void StoreVelocity(BodyRecord& body);

		void ProcessEvents();
		Touch& MarkChanged(const EntityPair& entities);
		void BeginTouch(const ShapePair& shapes, b2ShapeId shapeA, b2ShapeId shapeB, b2ContactId contact);
		void EndTouch(const ShapePair& shapes);
		void LocateCollision(const Touch& touch, ContactEvent2D& event) const;

		BodyRecord* PrepareDynamicBody(Entity entity);
		void ApplyForces(const BodyRecord& body, const glm::dvec2& force, double torque);
		void ApplyImpulses(BodyRecord& body, const glm::dvec2& impulse, double angularImpulse);
		double GetTorque(const BodyRecord& body, const glm::vec2& push, const glm::vec2& point) const;

		const ShapeOwner* FindQueryable(b2ShapeId shape, bool includeTriggers) const;
		std::vector<Entity> Overlap(const glm::vec2& origin, const b2ShapeProxy& proxy, uint32_t layers, bool includeTriggers);

		static float OnRayHit(b2ShapeId shape, b2Pos point, b2Vec2 normal, float fraction, void* context);
		static bool OnOverlap(b2ShapeId shape, void* context);
		static bool OnWakeOverlap(b2ShapeId shape, void* context);

		Scene& SimulatedScene;
		PhysicsSettings Settings;
		float FixedTimestep = 0.0f;
		b2WorldId WorldId = b2_nullWorldId;
		// Counts the passes that take on the scene, to tell what a pass has seen.
		uint64_t Generation = 0;
		uint64_t StepCount = 0;

		std::unordered_map<Entity, Placement> Placements;
		std::unordered_map<Entity, BodyRecord> Bodies;
		ShapeMap<BoxCollider2DComponent> Boxes;
		ShapeMap<CircleCollider2DComponent> Circles;
		ShapeMap<CapsuleCollider2DComponent> Capsules;
		// The collider of every shape Box2D has, by its stored id.
		std::unordered_map<uint64_t, ShapeOwner> Owners;

		// The bodies changed in a pass, and where the bodies are that may need waking for it.
		std::vector<Entity> ChangedBodies;
		std::vector<b2AABB> WakeRegions;
		std::vector<b2BodyId> BodiesToWake;

		std::unordered_map<ShapePair, EntityPair, PairHash> TouchingShapes;
		std::unordered_map<EntityPair, Touch, PairHash> TouchingEntities;
		std::vector<std::pair<EntityPair, Touch*>> ChangedPairs;
		std::vector<ContactEvent2D> Events;

		// Kept between passes, to save their memory.
		std::vector<Entity> PlacementPath;
		std::vector<Entity> SubtreeStack;
		std::vector<Entity> UnseenBodies;
		std::vector<ShapeKey> UnseenShapes;
		std::vector<BodyRecord*> MovingBodies;
		std::vector<Entity> TargetedBodies;
	};

	const Placement& PhysicsWorld2D::Data::GetPlacement(Entity entity)
	{
		if (const auto known = Placements.find(entity); known != Placements.end())
			return known->second;

		// Up to the first entity whose placement is known, or to the root, then back down:
		// hierarchies can be deeper than the call stack.
		PlacementPath.clear();
		const Placement* above = nullptr;
		for (Entity current = entity; current; current = current.GetParent())
		{
			if (const auto known = Placements.find(current); known != Placements.end())
			{
				above = &known->second;
				break;
			}
			PlacementPath.push_back(current);
		}

		for (auto it = PlacementPath.rbegin(); it != PlacementPath.rend(); ++it)
		{
			const Entity current = *it;
			const Affine2D local = Affine2D::FromTransform(current.GetComponent<TransformComponent>());
			Placement placement;
			placement.World = above ? above->World * local : local;
			placement.Active = (!above || above->Active) && current.IsActive();
			placement.Depth = above ? above->Depth + 1 : 0;
			if (current.HasComponent<Rigidbody2DComponent>())
				placement.Body = current;
			else if (above && above->Body)
			{
				placement.Body = above->Body;
				placement.Relative = above->Relative * local;
			}
			above = &Placements.emplace(current, placement).first->second;
		}
		return *above;
	}

	template<typename Collider>
	ShapeMap<Collider>& PhysicsWorld2D::Data::GetShapes()
	{
		if constexpr (KindOf<Collider>() == ColliderKind::Box)
			return Boxes;
		else if constexpr (KindOf<Collider>() == ColliderKind::Circle)
			return Circles;
		else
			return Capsules;
	}

	template<typename Function>
	void PhysicsWorld2D::Data::VisitShapes(ColliderKind kind, Function&& function)
	{
		switch (kind)
		{
			case ColliderKind::Box: function(Boxes); return;
			case ColliderKind::Circle: function(Circles); return;
			case ColliderKind::Capsule: function(Capsules); return;
		}
		ST_CORE_ASSERT(false, "Unknown collider kind {0}", (int)kind);
	}

	void PhysicsWorld2D::Data::SyncAll()
	{
		ST_PROFILE_FUNCTION();

		Generation++;
		Placements.clear();
		for (const EntityHandle handle : SimulatedScene.GetAllEntitiesWith<Rigidbody2DComponent>())
			SyncBody(Entity(handle, &SimulatedScene));
		SyncColliders<BoxCollider2DComponent>();
		SyncColliders<CircleCollider2DComponent>();
		SyncColliders<CapsuleCollider2DComponent>();

		// Bodies go first: their shapes go with them.
		SweepBodies();
		SweepShapes<BoxCollider2DComponent>();
		SweepShapes<CircleCollider2DComponent>();
		SweepShapes<CapsuleCollider2DComponent>();
		FinishChanges();
	}

	void PhysicsWorld2D::Data::SyncSubtree(Entity root)
	{
		Generation++;
		Placements.clear();
		if (BodyRecord* body = SyncBody(root))
		{
			// The colliders of the body are those of its entity and of the active entities
			// below, down to entities with bodies of their own.
			SubtreeStack.clear();
			SubtreeStack.push_back(root);
			while (!SubtreeStack.empty())
			{
				const Entity entity = SubtreeStack.back();
				SubtreeStack.pop_back();
				if (!GetPlacement(entity).Active)
					continue;

				SyncCollidersOf(entity, *body);
				const size_t childCount = entity.GetChildCount();
				for (size_t index = 0; index < childCount; index++)
				{
					const Entity child = entity.GetChild(index);
					if (!child.HasComponent<Rigidbody2DComponent>())
						SubtreeStack.push_back(child);
				}
			}

			// Colliders that are no longer part of the body.
			UnseenShapes.clear();
			for (const ShapeKey& key : body->Shapes)
				if (!IsSeen(key))
					UnseenShapes.push_back(key);
			for (const ShapeKey& key : UnseenShapes)
				DestroyShape(key);
		}
		FinishChanges();
	}

	BodyRecord* PhysicsWorld2D::Data::SyncBody(Entity entity)
	{
		const Placement& placement = GetPlacement(entity);
		b2Vec2 position;
		b2Rot rotation;
		if (!placement.Active || !GetPose(placement.World, position, rotation))
			return nullptr;

		auto found = Bodies.find(entity);
		if (found != Bodies.end() && found->second.Implicit)
		{
			DestroyBody(entity);
			found = Bodies.end();
		}

		const Rigidbody2DComponent& component = entity.GetComponent<Rigidbody2DComponent>();
		BodyRecord* body = nullptr;
		if (found == Bodies.end())
			body = &CreateBody(entity, placement.World, position, rotation, &component);
		else
		{
			body = &found->second;
			MoveBody(*body, placement.World, position, rotation);
			ApplyProperties(*body, component);
			PlaceBody(*body);
		}

		const Entity parent = entity.GetParent();
		body->ParentBody = parent ? GetPlacement(parent).Body : Entity();
		body->Depth = placement.Depth;
		body->Seen = Generation;
		return body;
	}

	BodyRecord* PhysicsWorld2D::Data::SyncImplicitBody(Entity entity, const Placement& placement)
	{
		auto found = Bodies.find(entity);
		// Synced already, for another collider of the entity.
		if (found != Bodies.end() && found->second.Seen == Generation)
			return &found->second;

		b2Vec2 position;
		b2Rot rotation;
		if (!GetPose(placement.World, position, rotation))
			return nullptr;

		if (found != Bodies.end() && !found->second.Implicit)
		{
			DestroyBody(entity);
			found = Bodies.end();
		}

		BodyRecord* body = nullptr;
		if (found == Bodies.end())
			body = &CreateBody(entity, placement.World, position, rotation, nullptr);
		else
		{
			body = &found->second;
			MoveBody(*body, placement.World, position, rotation);
			PlaceBody(*body);
		}

		body->ParentBody = Entity();
		body->Depth = placement.Depth;
		body->Seen = Generation;
		return body;
	}

	BodyRecord* PhysicsWorld2D::Data::FindSyncedBody(Entity entity)
	{
		const auto found = Bodies.find(entity);
		return found != Bodies.end() && found->second.Seen == Generation ? &found->second : nullptr;
	}

	BodyRecord& PhysicsWorld2D::Data::CreateBody(Entity entity, const Affine2D& world, b2Vec2 position, b2Rot rotation, const Rigidbody2DComponent* component)
	{
		b2BodyDef definition = b2DefaultBodyDef();
		definition.type = component ? ToBodyType(component->Type) : b2_staticBody;
		definition.position = b2ToPos(position);
		definition.rotation = rotation;

		BodyRecord& body = Bodies[entity];
		body.Owner = entity;
		body.Id = b2CreateBody(WorldId, &definition);
		body.Implicit = component == nullptr;
		body.World = world;
		body.Position = position;
		body.Rotation = rotation;
		body.ShapeFrame = GetShapeFrame(world, rotation);

		// What Box2D made the body with, for ApplyProperties to change what differs.
		Rigidbody2DComponent& applied = body.Applied;
		applied.Type = component ? component->Type : RigidbodyType::Static;
		applied.LinearVelocity = FromBox2D(b2Body_GetLinearVelocity(body.Id));
		applied.AngularVelocity = b2Body_GetAngularVelocity(body.Id);
		applied.GravityScale = b2Body_GetGravityScale(body.Id);
		applied.LinearDamping = b2Body_GetLinearDamping(body.Id);
		applied.AngularDamping = b2Body_GetAngularDamping(body.Id);
		applied.FixedRotation = b2Body_GetMotionLocks(body.Id).angularZ;
		applied.Bullet = b2Body_IsBullet(body.Id);
		applied.AllowSleep = b2Body_IsSleepingEnabled(body.Id);

		// A dynamic body without colliders needs a mass too.
		body.MassChanged = true;
		ListChange(body);
		if (component)
			ApplyProperties(body, *component);
		return body;
	}

	void PhysicsWorld2D::Data::MoveBody(BodyRecord& body, const Affine2D& world, b2Vec2 position, b2Rot rotation)
	{
		if (Same(world, body.World))
			return;

		NoteBounds(body);
		body.World = world;
		body.Position = position;
		body.Rotation = rotation;
		body.PoseChanged = true;
		body.WakeAround = true;
		ListChange(body);
		UpdateShapeFrame(body);
	}

	void PhysicsWorld2D::Data::PlaceBody(BodyRecord& body)
	{
		if (!std::exchange(body.PoseChanged, false))
			return;

		// A kinematic body travels to where its entity was moved in the next step, at the
		// velocity that takes it there, which carries and pushes what it touches as a moving
		// body does. A move further than MaxSpeed covers in a step is no motion, such as a
		// body sent back to the start, and puts the body there at once.
		const b2Vec2 from = b2ToVec2(b2Body_GetPosition(body.Id));
		if (body.Applied.Type == RigidbodyType::Kinematic && b2Distance(from, body.Position) <= MaxSpeed * FixedTimestep)
		{
			b2Body_SetTargetTransform(body.Id, b2WorldTransform{ b2ToPos(body.Position), body.Rotation }, FixedTimestep, true);
			if (!std::exchange(body.Targeted, true))
				TargetedBodies.push_back(body.Owner);
			return;
		}

		b2Body_SetTransform(body.Id, b2ToPos(body.Position), body.Rotation);
		if (std::exchange(body.Targeted, false))
			RestoreVelocity(body);
		if (body.Applied.Type != RigidbodyType::Static)
			b2Body_SetAwake(body.Id, true);
	}

	void PhysicsWorld2D::Data::RestoreVelocity(const BodyRecord& body)
	{
		b2Body_SetLinearVelocity(body.Id, ToBox2D(LimitLength(body.Applied.LinearVelocity, MaxSpeed)));
		b2Body_SetAngularVelocity(body.Id, std::clamp(body.Applied.AngularVelocity, -c_AngularSpeedBound, c_AngularSpeedBound));
	}

	void PhysicsWorld2D::Data::FinishTargets()
	{
		// Box2D comes close to the target, not exactly to it: the body is put there, and has
		// the velocity of its component again, which the transform did not change.
		for (const Entity entity : TargetedBodies)
		{
			const auto found = Bodies.find(entity);
			if (found == Bodies.end() || !found->second.Targeted)
				continue;

			BodyRecord& body = found->second;
			body.Targeted = false;
			b2Body_SetTransform(body.Id, b2ToPos(body.Position), body.Rotation);
			RestoreVelocity(body);
		}
		TargetedBodies.clear();
	}

	void PhysicsWorld2D::Data::UpdateShapeFrame(BodyRecord& body)
	{
		// The shapes are made again when the entity is scaled, or turned under a parent that
		// is stretched, which changes its shape in the world.
		const glm::mat2 frame = GetShapeFrame(body.World, body.Rotation);
		if (NearlySame(frame, body.ShapeFrame))
			return;
		body.ShapeFrame = frame;
		body.ShapeVersion++;
	}

	void PhysicsWorld2D::Data::ApplyProperties(BodyRecord& body, const Rigidbody2DComponent& component)
	{
		Rigidbody2DComponent& applied = body.Applied;
		bool changed = false;
		if (component.Type != applied.Type)
		{
			NoteBounds(body);
			b2Body_SetType(body.Id, ToBodyType(component.Type));
			applied.Type = component.Type;
			// The velocity of the body may be gone with its old type; the component's is given
			// again below when it differs.
			applied.LinearVelocity = FromBox2D(b2Body_GetLinearVelocity(body.Id));
			applied.AngularVelocity = b2Body_GetAngularVelocity(body.Id);
			body.MassChanged = true;
			body.WakeAround = true;
			ListChange(body);
			changed = true;
		}
		if (!Same(component.GravityScale, applied.GravityScale) && std::isfinite(component.GravityScale))
		{
			b2Body_SetGravityScale(body.Id, std::clamp(component.GravityScale, -GravityLimit, GravityLimit));
			applied.GravityScale = component.GravityScale;
			changed = true;
		}
		if (!Same(component.LinearDamping, applied.LinearDamping) && std::isfinite(component.LinearDamping))
		{
			b2Body_SetLinearDamping(body.Id, std::max(component.LinearDamping, 0.0f));
			applied.LinearDamping = component.LinearDamping;
			changed = true;
		}
		if (!Same(component.AngularDamping, applied.AngularDamping) && std::isfinite(component.AngularDamping))
		{
			b2Body_SetAngularDamping(body.Id, std::max(component.AngularDamping, 0.0f));
			applied.AngularDamping = component.AngularDamping;
			changed = true;
		}
		if (component.FixedRotation != applied.FixedRotation)
		{
			b2MotionLocks locks = {};
			locks.angularZ = component.FixedRotation;
			b2Body_SetMotionLocks(body.Id, locks);
			applied.FixedRotation = component.FixedRotation;
			body.MassChanged = true;
			ListChange(body);
			changed = true;
		}
		if (component.Bullet != applied.Bullet)
		{
			b2Body_SetBullet(body.Id, component.Bullet);
			applied.Bullet = component.Bullet;
			changed = true;
		}
		if (component.AllowSleep != applied.AllowSleep)
		{
			b2Body_EnableSleeping(body.Id, component.AllowSleep);
			applied.AllowSleep = component.AllowSleep;
			changed = true;
		}
		if (!Same(component.LinearVelocity, applied.LinearVelocity) && IsFinite(component.LinearVelocity))
		{
			b2Body_SetLinearVelocity(body.Id, ToBox2D(LimitLength(component.LinearVelocity, MaxSpeed)));
			applied.LinearVelocity = component.LinearVelocity;
			changed = true;
		}
		if (!Same(component.AngularVelocity, applied.AngularVelocity) && std::isfinite(component.AngularVelocity))
		{
			b2Body_SetAngularVelocity(body.Id, std::clamp(component.AngularVelocity, -c_AngularSpeedBound, c_AngularSpeedBound));
			applied.AngularVelocity = component.AngularVelocity;
			changed = true;
		}

		// A sleeping body would not notice.
		if (changed && applied.Type != RigidbodyType::Static)
			b2Body_SetAwake(body.Id, true);
	}

	void PhysicsWorld2D::Data::DestroyBody(Entity entity)
	{
		const auto found = Bodies.find(entity);
		ST_CORE_ASSERT(found != Bodies.end(), "The body to destroy is not known");
		BodyRecord& body = found->second;
		if (body.LiveShapes > 0)
			WakeRegions.push_back(b2Body_ComputeBounds(body.Id));

		// Box2D takes the shapes along with the body.
		for (const ShapeKey& key : body.Shapes)
		{
			VisitShapes(key.Kind, [&](auto& shapes)
			{
				const auto shape = shapes.find(key.Collider);
				ST_CORE_ASSERT(shape != shapes.end(), "A shape of the body is not known");
				if (B2_IS_NON_NULL(shape->second.Id))
					Owners.erase(b2StoreShapeId(shape->second.Id));
				shapes.erase(shape);
			});
		}
		b2DestroyBody(body.Id);
		Bodies.erase(found);
	}

	void PhysicsWorld2D::Data::SweepBodies()
	{
		UnseenBodies.clear();
		for (const auto& [entity, body] : Bodies)
			if (body.Seen != Generation)
				UnseenBodies.push_back(entity);
		for (const Entity entity : UnseenBodies)
			DestroyBody(entity);
	}

	template<typename Collider>
	void PhysicsWorld2D::Data::SyncColliders()
	{
		for (const EntityHandle handle : SimulatedScene.GetAllEntitiesWith<Collider>())
		{
			const Entity entity(handle, &SimulatedScene);
			const Placement& placement = GetPlacement(entity);
			if (!placement.Active)
				continue;
			BodyRecord* body = placement.Body ? FindSyncedBody(placement.Body) : SyncImplicitBody(entity, placement);
			if (body)
				SyncShape(entity, entity.GetComponent<Collider>(), placement.Relative, *body);
		}
	}

	void PhysicsWorld2D::Data::SyncCollidersOf(Entity entity, BodyRecord& body)
	{
		const Affine2D& relative = GetPlacement(entity).Relative;
		if (const BoxCollider2DComponent* box = entity.TryGetComponent<BoxCollider2DComponent>())
			SyncShape(entity, *box, relative, body);
		if (const CircleCollider2DComponent* circle = entity.TryGetComponent<CircleCollider2DComponent>())
			SyncShape(entity, *circle, relative, body);
		if (const CapsuleCollider2DComponent* capsule = entity.TryGetComponent<CapsuleCollider2DComponent>())
			SyncShape(entity, *capsule, relative, body);
	}

	template<typename Collider>
	void PhysicsWorld2D::Data::SyncShape(Entity entity, const Collider& collider, const Affine2D& relative, BodyRecord& body)
	{
		ShapeMap<Collider>& shapes = GetShapes<Collider>();
		if (const auto found = shapes.find(entity); found != shapes.end())
		{
			ShapeRecord<Collider>& shape = found->second;
			if (shape.Body == body.Owner && shape.BodyVersion == body.ShapeVersion && Same(shape.Applied, collider) && Same(shape.Relative, relative))
			{
				shape.Seen = Generation;
				return;
			}
			DestroyShape(shapes, found);
		}

		ShapeRecord<Collider> shape;
		shape.Body = body.Owner;
		shape.BodyVersion = body.ShapeVersion;
		shape.Applied = collider;
		shape.Relative = relative;
		shape.Seen = Generation;

		Affine2D toBody;
		toBody.X = body.ShapeFrame * relative.X;
		toBody.Y = body.ShapeFrame * relative.Y;
		toBody.Origin = body.ShapeFrame * relative.Origin;
		shape.Id = CreateShape(body.Id, collider, toBody);
		if (B2_IS_NON_NULL(shape.Id))
		{
			Owners[b2StoreShapeId(shape.Id)] = { entity, body.Owner, KindOf<Collider>(), collider.IsTrigger };
			body.LiveShapes++;
			body.MassChanged = true;
			body.WakeAround = true;
			ListChange(body);
		}
		body.Shapes.push_back({ entity, KindOf<Collider>() });
		shapes.emplace(entity, std::move(shape));
	}

	template<typename Collider>
	void PhysicsWorld2D::Data::DestroyShape(ShapeMap<Collider>& shapes, typename ShapeMap<Collider>::iterator shape)
	{
		const auto owner = Bodies.find(shape->second.Body);
		ST_CORE_ASSERT(owner != Bodies.end(), "The body of a shape is not known");
		BodyRecord& body = owner->second;
		if (B2_IS_NON_NULL(shape->second.Id))
		{
			NoteBounds(body);
			Owners.erase(b2StoreShapeId(shape->second.Id));
			b2DestroyShape(shape->second.Id, false);
			body.LiveShapes--;
			body.MassChanged = true;
			ListChange(body);
		}
		std::erase(body.Shapes, ShapeKey{ shape->first, KindOf<Collider>() });
		shapes.erase(shape);
	}

	void PhysicsWorld2D::Data::DestroyShape(const ShapeKey& key)
	{
		VisitShapes(key.Kind, [&](auto& shapes)
		{
			DestroyShape(shapes, shapes.find(key.Collider));
		});
	}

	bool PhysicsWorld2D::Data::IsSeen(const ShapeKey& key)
	{
		bool seen = false;
		VisitShapes(key.Kind, [&](auto& shapes)
		{
			seen = shapes.find(key.Collider)->second.Seen == Generation;
		});
		return seen;
	}

	template<typename Collider>
	void PhysicsWorld2D::Data::SweepShapes()
	{
		ShapeMap<Collider>& shapes = GetShapes<Collider>();
		for (auto it = shapes.begin(); it != shapes.end();)
		{
			const auto shape = it++;
			if (shape->second.Seen != Generation)
				DestroyShape(shapes, shape);
		}
	}

	void PhysicsWorld2D::Data::ListChange(BodyRecord& body)
	{
		if (body.Listed)
			return;
		body.Listed = true;
		ChangedBodies.push_back(body.Owner);
	}

	void PhysicsWorld2D::Data::NoteBounds(BodyRecord& body)
	{
		if (body.LiveShapes == 0 || body.BoundsNoted == Generation)
			return;
		WakeRegions.push_back(b2Body_ComputeBounds(body.Id));
		body.BoundsNoted = Generation;
	}

	void PhysicsWorld2D::Data::FinishChanges()
	{
		for (const Entity entity : ChangedBodies)
		{
			const auto found = Bodies.find(entity);
			if (found == Bodies.end())
				continue;
			BodyRecord& body = found->second;
			if (body.MassChanged)
				UpdateMass(body);
			if (body.WakeAround && body.LiveShapes > 0)
				WakeRegions.push_back(b2Body_ComputeBounds(body.Id));
			body.Listed = false;
			body.MassChanged = false;
			body.WakeAround = false;
		}
		ChangedBodies.clear();

		// Box2D wakes nothing for static bodies that move or change, nor for what disappears:
		// what sleeps next to them would float, or not notice them.
		BodiesToWake.clear();
		const b2QueryFilter filter = { c_QueryBit, B2_DEFAULT_MASK_BITS };
		for (const b2AABB& region : WakeRegions)
			b2World_OverlapAABB(WorldId, b2Pos_zero, region, filter, OnWakeOverlap, this);
		for (const b2BodyId body : BodiesToWake)
			b2Body_SetAwake(body, true);
		WakeRegions.clear();
	}

	void PhysicsWorld2D::Data::UpdateMass(BodyRecord& body)
	{
		b2Body_UpdateMassFromShapes(body.Id);
		if (b2Body_GetType(body.Id) != b2_dynamicBody)
			return;

		b2MassData mass = b2Body_GetMassData(body.Id);
		if (mass.mass >= MinimumMass)
			return;
		if (mass.mass > 0.0f)
		{
			// The slightest push would fling lighter bodies further than floats reach.
			mass.rotationalInertia *= MinimumMass / mass.mass;
			mass.mass = MinimumMass;
		}
		else
		{
			mass.mass = c_FallbackMass;
			mass.center = b2Vec2_zero;
			mass.rotationalInertia = c_FallbackInertia;
		}
		b2Body_SetMassData(body.Id, mass);
	}

	void PhysicsWorld2D::Data::WriteBack()
	{
		ST_PROFILE_FUNCTION();

		Placements.clear();
		MovingBodies.clear();
		for (auto& entry : Bodies)
			if (!entry.second.Implicit && entry.second.Applied.Type != RigidbodyType::Static)
				MovingBodies.push_back(&entry.second);
		// Bodies above first: a body below keeps its place in the world when one above moves.
		std::sort(MovingBodies.begin(), MovingBodies.end(), [](const BodyRecord* a, const BodyRecord* b) { return a->Depth < b->Depth; });

		for (BodyRecord* body : MovingBodies)
		{
			const b2Vec2 position = b2ToVec2(b2Body_GetPosition(body->Id));
			const b2Rot rotation = b2Body_GetRotation(body->Id);
			const bool moved = !Same(position, body->Position) || !Same(rotation, body->Rotation);
			if (moved || ParentWasWritten(*body))
				WriteTransform(*body, position, rotation, moved);
			StoreVelocity(*body);
		}
	}

	bool PhysicsWorld2D::Data::ParentWasWritten(const BodyRecord& body) const
	{
		if (!body.ParentBody)
			return false;
		const auto parent = Bodies.find(body.ParentBody);
		return parent != Bodies.end() && parent->second.Written == StepCount;
	}

	void PhysicsWorld2D::Data::WriteTransform(BodyRecord& body, b2Vec2 position, b2Rot rotation, bool moved)
	{
		const Entity entity = body.Owner;
		if (!moved && Same(GetPlacement(entity).World, body.World))
			return;

		// The transform is relative to the parent, whose axes may be turned, scaled unevenly
		// and mirrored: where the body went is taken back into the space of the parent.
		const Entity parent = entity.GetParent();
		const Affine2D parentWorld = parent ? GetPlacement(parent).World : Affine2D();
		const glm::dvec2 parentX(parentWorld.X);
		const glm::dvec2 parentY(parentWorld.Y);
		const double determinant = Cross(parentX, parentY);
		// A parent flattened to a line or a point leaves no transform that puts the entity there.
		if (!(determinant != 0.0) || !std::isfinite(determinant))
			return;
		const auto toParent = [&](const glm::dvec2& vector)
		{
			return glm::dvec2(Cross(vector, parentY), Cross(parentX, vector)) / determinant;
		};

		TransformComponent& transform = entity.GetComponent<TransformComponent>();
		const glm::dvec2 translation = toParent(glm::dvec2(position.x, position.y) - glm::dvec2(parentWorld.Origin));

		// The rotation that turns the axis the entity faces along (see GetFacing) to where the
		// body faces now. An entity with neither axis faces nowhere and keeps its rotation.
		const glm::dvec2 facing(rotation.c, rotation.s);
		double angle = transform.Rotation;
		if (transform.Scale.x != 0.0f)
		{
			const glm::dvec2 axis = toParent(facing) * (transform.Scale.x < 0.0f ? -1.0 : 1.0);
			angle = std::atan2(axis.y, axis.x);
		}
		else if (transform.Scale.y != 0.0f)
		{
			const glm::dvec2 axis = toParent({ -facing.y, facing.x }) * (transform.Scale.y < 0.0f ? -1.0 : 1.0);
			angle = std::atan2(-axis.x, axis.y);
		}
		if (!IsFinite(translation) || !std::isfinite(angle))
			return;

		transform.Translation.x = (float)translation.x;
		transform.Translation.y = (float)translation.y;
		transform.Rotation = (float)angle;

		Placements.erase(entity);
		body.World = GetPlacement(entity).World;
		body.Position = position;
		body.Rotation = rotation;
		body.Written = StepCount;
		UpdateShapeFrame(body);
	}

	void PhysicsWorld2D::Data::StoreVelocity(BodyRecord& body)
	{
		if (body.Implicit || body.Applied.Type == RigidbodyType::Static)
			return;
		Rigidbody2DComponent& component = body.Owner.GetComponent<Rigidbody2DComponent>();
		component.LinearVelocity = FromBox2D(b2Body_GetLinearVelocity(body.Id));
		component.AngularVelocity = b2Body_GetAngularVelocity(body.Id);
		body.Applied.LinearVelocity = component.LinearVelocity;
		body.Applied.AngularVelocity = component.AngularVelocity;
	}

	void PhysicsWorld2D::Data::ProcessEvents()
	{
		ST_PROFILE_FUNCTION();

		Events.clear();
		ChangedPairs.clear();

		// Ends go first, so that colliders made again, which stop and start touching in the
		// same step, keep touching.
		const b2ContactEvents contacts = b2World_GetContactEvents(WorldId);
		const b2SensorEvents sensors = b2World_GetSensorEvents(WorldId);
		for (int index = 0; index < contacts.endCount; index++)
		{
			const b2ContactEndTouchEvent& event = contacts.endEvents[index];
			EndTouch(MakeCollisionPair(event.shapeIdA, event.shapeIdB));
		}
		for (int index = 0; index < sensors.endCount; index++)
		{
			const b2SensorEndTouchEvent& event = sensors.endEvents[index];
			EndTouch(MakeTriggerPair(event.sensorShapeId, event.visitorShapeId));
		}
		for (int index = 0; index < contacts.beginCount; index++)
		{
			const b2ContactBeginTouchEvent& event = contacts.beginEvents[index];
			BeginTouch(MakeCollisionPair(event.shapeIdA, event.shapeIdB), event.shapeIdA, event.shapeIdB, event.contactId);
		}
		for (int index = 0; index < sensors.beginCount; index++)
		{
			const b2SensorBeginTouchEvent& event = sensors.beginEvents[index];
			BeginTouch(MakeTriggerPair(event.sensorShapeId, event.visitorShapeId), event.sensorShapeId, event.visitorShapeId, b2_nullContactId);
		}

		for (const auto& [entities, touch] : ChangedPairs)
		{
			if (touch->CountBefore > 0 && touch->Count == 0)
			{
				ContactEvent2D& event = Events.emplace_back(touch->Event);
				event.Type = entities.Trigger ? ContactEventType::TriggerEnd : ContactEventType::CollisionEnd;
			}
		}
		for (const auto& [entities, touch] : ChangedPairs)
		{
			if (touch->CountBefore == 0 && touch->Count > 0)
			{
				ContactEvent2D& event = Events.emplace_back(touch->Event);
				event.Type = entities.Trigger ? ContactEventType::TriggerBegin : ContactEventType::CollisionBegin;
				if (!entities.Trigger)
					LocateCollision(*touch, event);
			}
		}
		for (const auto& [entities, touch] : ChangedPairs)
			if (touch->Count == 0)
				TouchingEntities.erase(entities);
	}

	Touch& PhysicsWorld2D::Data::MarkChanged(const EntityPair& entities)
	{
		Touch& touch = TouchingEntities[entities];
		if (touch.Step != StepCount)
		{
			touch.Step = StepCount;
			touch.CountBefore = touch.Count;
			touch.FirstContact = b2_nullContactId;
			ChangedPairs.emplace_back(entities, &touch);
		}
		return touch;
	}

	void PhysicsWorld2D::Data::BeginTouch(const ShapePair& shapes, b2ShapeId shapeA, b2ShapeId shapeB, b2ContactId contact)
	{
		const auto foundA = Owners.find(b2StoreShapeId(shapeA));
		const auto foundB = Owners.find(b2StoreShapeId(shapeB));
		if (foundA == Owners.end() || foundB == Owners.end())
			return;
		const ShapeOwner& a = foundA->second;
		const ShapeOwner& b = foundB->second;

		const EntityPair entities = { a.Collider, b.Collider, shapes.Trigger };
		if (!TouchingShapes.emplace(shapes, entities).second)
			return;

		Touch& touch = MarkChanged(entities);
		if (touch.Count == 0 && touch.CountBefore == 0)
		{
			touch.Event.ColliderA = a.Collider;
			touch.Event.ColliderB = b.Collider;
			touch.FirstContact = contact;
		}
		// The colliders may have moved to other bodies since they began touching.
		const bool inOrder = touch.Event.ColliderA == a.Collider;
		touch.Event.BodyA = inOrder ? a.Body : b.Body;
		touch.Event.BodyB = inOrder ? b.Body : a.Body;
		touch.Count++;
	}

	void PhysicsWorld2D::Data::EndTouch(const ShapePair& shapes)
	{
		const auto found = TouchingShapes.find(shapes);
		if (found == TouchingShapes.end())
			return;
		const EntityPair entities = found->second;
		TouchingShapes.erase(found);

		Touch& touch = MarkChanged(entities);
		ST_CORE_ASSERT(touch.Count > 0, "Two entities stopped touching more often than they started");
		touch.Count--;
	}

	void PhysicsWorld2D::Data::LocateCollision(const Touch& touch, ContactEvent2D& event) const
	{
		if (B2_IS_NULL(touch.FirstContact) || !b2Contact_IsValid(touch.FirstContact))
			return;
		const b2ContactData contact = b2Contact_GetData(touch.FirstContact);
		const b2Manifold& manifold = contact.manifold;
		if (manifold.pointCount <= 0)
			return;

		// The points are kept relative to the center of mass of the first body.
		const b2Pos center = b2Body_GetWorldCenter(b2Shape_GetBody(contact.shapeIdA));
		glm::vec2 sum = { 0.0f, 0.0f };
		for (int index = 0; index < manifold.pointCount; index++)
			sum += FromBox2D(b2ToVec2(b2OffsetPos(center, manifold.points[index].anchorA)));
		event.Point = sum / (float)manifold.pointCount;

		// Box2D's normal points from its first shape to its second, which may be B.
		const auto owner = Owners.find(b2StoreShapeId(contact.shapeIdA));
		const bool reversed = owner != Owners.end() && owner->second.Collider != event.ColliderA;
		event.Normal = reversed ? -FromBox2D(manifold.normal) : FromBox2D(manifold.normal);
	}

	BodyRecord* PhysicsWorld2D::Data::PrepareDynamicBody(Entity entity)
	{
		const bool ofScene = entity.GetScene() == &SimulatedScene && entity.IsValid();
		ST_CORE_VERIFY(ofScene, "The physics of a scene acts on entities of the scene");
		if (!ofScene)
			return nullptr;
		const bool hasBody = entity.HasComponent<Rigidbody2DComponent>();
		ST_CORE_VERIFY(hasBody, "The entity '{0}' has no {1} component", entity.GetName(), ComponentName<Rigidbody2DComponent>);
		if (!hasBody)
			return nullptr;

		SyncSubtree(entity);
		BodyRecord* body = FindSyncedBody(entity);
		return body && b2Body_GetType(body->Id) == b2_dynamicBody ? body : nullptr;
	}

	void PhysicsWorld2D::Data::ApplyForces(const BodyRecord& body, const glm::dvec2& force, double torque)
	{
		// A force acts for the whole of the next step.
		const double seconds = FixedTimestep;
		const double mass = b2Body_GetMass(body.Id);
		const glm::dvec2 limitedForce = force * GetPushScale(glm::length(force) * seconds / mass);
		b2Body_ApplyForceToCenter(body.Id, ToBox2D(glm::vec2(limitedForce)), true);

		// A body that cannot turn has no inertia.
		const double inertia = b2Body_GetRotationalInertia(body.Id);
		if (torque != 0.0 && inertia > 0.0)
			b2Body_ApplyTorque(body.Id, ToFloat(torque * GetPushScale(std::abs(torque) * seconds / inertia)), true);
	}

	void PhysicsWorld2D::Data::ApplyImpulses(BodyRecord& body, const glm::dvec2& impulse, double angularImpulse)
	{
		const double mass = b2Body_GetMass(body.Id);
		const glm::dvec2 limitedImpulse = impulse * GetPushScale(glm::length(impulse) / mass);
		b2Body_ApplyLinearImpulseToCenter(body.Id, ToBox2D(glm::vec2(limitedImpulse)), true);

		const double inertia = b2Body_GetRotationalInertia(body.Id);
		if (angularImpulse != 0.0 && inertia > 0.0)
			b2Body_ApplyAngularImpulse(body.Id, ToFloat(angularImpulse * GetPushScale(std::abs(angularImpulse) / inertia)), true);
		StoreVelocity(body);
	}

	double PhysicsWorld2D::Data::GetTorque(const BodyRecord& body, const glm::vec2& push, const glm::vec2& point) const
	{
		// A push off the center of mass turns the body as much as it is off.
		const glm::dvec2 center(FromBox2D(b2ToVec2(b2Body_GetWorldCenter(body.Id))));
		return Cross(glm::dvec2(point) - center, glm::dvec2(push));
	}

	const ShapeOwner* PhysicsWorld2D::Data::FindQueryable(b2ShapeId shape, bool includeTriggers) const
	{
		const auto found = Owners.find(b2StoreShapeId(shape));
		if (found == Owners.end())
			return nullptr;
		const ShapeOwner& owner = found->second;
		if (owner.IsTrigger && !includeTriggers)
			return nullptr;
		// The scene may have changed since the last step.
		if (!owner.Collider.IsValid() || !owner.Collider.IsActiveInHierarchy() || !HasCollider(owner.Collider, owner.Kind))
			return nullptr;
		return &owner;
	}

	std::vector<Entity> PhysicsWorld2D::Data::Overlap(const glm::vec2& origin, const b2ShapeProxy& proxy, uint32_t layers, bool includeTriggers)
	{
		OverlapQuery query;
		query.World = this;
		query.IncludeTriggers = includeTriggers;
		const b2QueryFilter filter = { c_QueryBit, layers };
		b2World_OverlapShape(WorldId, b2ToPos(ToBox2D(origin)), &proxy, filter, OnOverlap, &query);
		return std::move(query.Found);
	}

	float PhysicsWorld2D::Data::OnRayHit(b2ShapeId shape, b2Pos point, b2Vec2 normal, float fraction, void* context)
	{
		RayQuery& query = *static_cast<RayQuery*>(context);
		// Box2D reports a shape the ray starts in as a hit without a normal. The ray goes on
		// without it, as it does without shapes that cannot be found.
		if (normal.x == 0.0f && normal.y == 0.0f)
			return -1.0f;
		const ShapeOwner* owner = query.World->FindQueryable(shape, query.IncludeTriggers);
		if (!owner)
			return -1.0f;
		if (!query.Found || fraction < query.Fraction)
		{
			query.Found = true;
			query.Fraction = fraction;
			query.Hit.Collider = owner->Collider;
			query.Hit.Body = owner->Body;
			query.Hit.Point = FromBox2D(b2ToVec2(point));
			query.Hit.Normal = FromBox2D(normal);
		}
		// Box2D looks no further than the closest hit from now on.
		return query.Fraction;
	}

	bool PhysicsWorld2D::Data::OnOverlap(b2ShapeId shape, void* context)
	{
		OverlapQuery& query = *static_cast<OverlapQuery*>(context);
		const ShapeOwner* owner = query.World->FindQueryable(shape, query.IncludeTriggers);
		if (owner && query.Known.insert(owner->Collider).second)
			query.Found.push_back(owner->Collider);
		return true;
	}

	bool PhysicsWorld2D::Data::OnWakeOverlap(b2ShapeId shape, void* context)
	{
		Data& data = *static_cast<Data*>(context);
		const b2BodyId body = b2Shape_GetBody(shape);
		if (b2Body_GetType(body) != b2_staticBody && !b2Body_IsAwake(body))
			data.BodiesToWake.push_back(body);
		return true;
	}

	Scope<PhysicsWorld2D> PhysicsWorld2D::Create(Scene& scene, const PhysicsSettings& settings)
	{
		ST_PROFILE_FUNCTION();

		const PhysicsSettings defaults;
		PhysicsSettings checked = settings;
		const bool stepsValid = settings.StepsPerSecond >= 1 && settings.StepsPerSecond <= PhysicsSettings::StepsPerSecondLimit;
		ST_CORE_VERIFY(stepsValid, "Physics cannot take {0} steps per second", settings.StepsPerSecond);
		if (!stepsValid)
			checked.StepsPerSecond = defaults.StepsPerSecond;
		const bool subStepsValid = settings.SubSteps >= 1 && settings.SubSteps <= PhysicsSettings::SubStepsLimit;
		ST_CORE_VERIFY(subStepsValid, "Physics cannot solve a step in {0} parts", settings.SubSteps);
		if (!subStepsValid)
			checked.SubSteps = defaults.SubSteps;
		const bool frameStepsValid = settings.MaxStepsPerFrame >= 1 && settings.MaxStepsPerFrame <= PhysicsSettings::StepsPerFrameLimit;
		ST_CORE_VERIFY(frameStepsValid, "Physics cannot take up to {0} steps per frame", settings.MaxStepsPerFrame);
		if (!frameStepsValid)
			checked.MaxStepsPerFrame = defaults.MaxStepsPerFrame;
		const bool gravityValid = IsFinite(settings.Gravity);
		ST_CORE_VERIFY(gravityValid, "Gravity cannot be ({0}, {1})", settings.Gravity.x, settings.Gravity.y);
		checked.Gravity = gravityValid ? LimitParts(settings.Gravity, GravityLimit) : defaults.Gravity;

		// Box2D reports through these, for every world.
		b2SetAssertCallback(OnBox2DAssert);
		b2SetLogCallback(OnBox2DLog);

		b2WorldDef definition = b2DefaultWorldDef();
		definition.gravity = ToBox2D(checked.Gravity);
		definition.maximumLinearSpeed = MaxSpeed;
		const b2WorldId world = b2CreateWorld(&definition);
		if (B2_IS_NULL(world))
		{
			ST_CORE_ERROR("The physics of a scene cannot start: there are {0} physics worlds already", MaxWorlds);
			return nullptr;
		}

		Scope<PhysicsWorld2D> physics(new PhysicsWorld2D(CreateScope<Data>(scene, checked, world)));
		physics->m_Data->SyncAll();
		return physics;
	}

	PhysicsWorld2D::PhysicsWorld2D(Scope<Data> data)
		: m_Data(std::move(data))
	{
	}

	PhysicsWorld2D::~PhysicsWorld2D()
	{
		b2DestroyWorld(m_Data->WorldId);
	}

	void PhysicsWorld2D::Step()
	{
		ST_PROFILE_FUNCTION();

		Data& data = *m_Data;
		data.SyncAll();
		b2World_Step(data.WorldId, data.FixedTimestep, (int)data.Settings.SubSteps);
		data.FinishTargets();
		data.StepCount++;
		data.WriteBack();
		data.ProcessEvents();
	}

	float PhysicsWorld2D::GetFixedTimestep() const
	{
		return m_Data->FixedTimestep;
	}

	uint64_t PhysicsWorld2D::GetStepCount() const
	{
		return m_Data->StepCount;
	}

	const PhysicsSettings& PhysicsWorld2D::GetSettings() const
	{
		return m_Data->Settings;
	}

	const glm::vec2& PhysicsWorld2D::GetGravity() const
	{
		return m_Data->Settings.Gravity;
	}

	void PhysicsWorld2D::SetGravity(const glm::vec2& gravity)
	{
		ST_CORE_VERIFY(IsFinite(gravity), "Gravity cannot be ({0}, {1})", gravity.x, gravity.y);
		if (!IsFinite(gravity))
			return;

		Data& data = *m_Data;
		data.Settings.Gravity = LimitParts(gravity, GravityLimit);
		b2World_SetGravity(data.WorldId, ToBox2D(data.Settings.Gravity));
		for (const auto& entry : data.Bodies)
			if (entry.second.Applied.Type != RigidbodyType::Static)
				b2Body_SetAwake(entry.second.Id, true);
	}

	const std::vector<ContactEvent2D>& PhysicsWorld2D::GetContactEvents() const
	{
		return m_Data->Events;
	}

	size_t PhysicsWorld2D::GetBodyCount() const
	{
		return m_Data->Bodies.size();
	}

	size_t PhysicsWorld2D::GetColliderCount() const
	{
		return m_Data->Owners.size();
	}

	void PhysicsWorld2D::ApplyForce(Entity entity, const glm::vec2& force)
	{
		ST_CORE_VERIFY(IsFinite(force), "A force cannot be ({0}, {1})", force.x, force.y);
		if (!IsFinite(force))
			return;
		if (const BodyRecord* body = m_Data->PrepareDynamicBody(entity))
			m_Data->ApplyForces(*body, glm::dvec2(force), 0.0);
	}

	void PhysicsWorld2D::ApplyForceAtPoint(Entity entity, const glm::vec2& force, const glm::vec2& point)
	{
		ST_CORE_VERIFY(IsFinite(force), "A force cannot be ({0}, {1})", force.x, force.y);
		ST_CORE_VERIFY(IsWithinQueryLimit(point), "A force cannot act at ({0}, {1})", point.x, point.y);
		if (!IsFinite(force) || !IsWithinQueryLimit(point))
			return;
		if (const BodyRecord* body = m_Data->PrepareDynamicBody(entity))
			m_Data->ApplyForces(*body, glm::dvec2(force), m_Data->GetTorque(*body, force, point));
	}

	void PhysicsWorld2D::ApplyImpulse(Entity entity, const glm::vec2& impulse)
	{
		ST_CORE_VERIFY(IsFinite(impulse), "An impulse cannot be ({0}, {1})", impulse.x, impulse.y);
		if (!IsFinite(impulse))
			return;
		if (BodyRecord* body = m_Data->PrepareDynamicBody(entity))
			m_Data->ApplyImpulses(*body, glm::dvec2(impulse), 0.0);
	}

	void PhysicsWorld2D::ApplyImpulseAtPoint(Entity entity, const glm::vec2& impulse, const glm::vec2& point)
	{
		ST_CORE_VERIFY(IsFinite(impulse), "An impulse cannot be ({0}, {1})", impulse.x, impulse.y);
		ST_CORE_VERIFY(IsWithinQueryLimit(point), "An impulse cannot act at ({0}, {1})", point.x, point.y);
		if (!IsFinite(impulse) || !IsWithinQueryLimit(point))
			return;
		if (BodyRecord* body = m_Data->PrepareDynamicBody(entity))
			m_Data->ApplyImpulses(*body, glm::dvec2(impulse), m_Data->GetTorque(*body, impulse, point));
	}

	void PhysicsWorld2D::ApplyTorque(Entity entity, float torque)
	{
		ST_CORE_VERIFY(std::isfinite(torque), "A torque cannot be {0}", torque);
		if (!std::isfinite(torque))
			return;
		if (const BodyRecord* body = m_Data->PrepareDynamicBody(entity))
			m_Data->ApplyForces(*body, glm::dvec2(0.0), torque);
	}

	void PhysicsWorld2D::ApplyAngularImpulse(Entity entity, float impulse)
	{
		ST_CORE_VERIFY(std::isfinite(impulse), "An angular impulse cannot be {0}", impulse);
		if (!std::isfinite(impulse))
			return;
		if (BodyRecord* body = m_Data->PrepareDynamicBody(entity))
			m_Data->ApplyImpulses(*body, glm::dvec2(0.0), impulse);
	}

	float PhysicsWorld2D::GetMass(Entity entity)
	{
		const BodyRecord* body = m_Data->PrepareDynamicBody(entity);
		return body ? b2Body_GetMass(body->Id) : 0.0f;
	}

	std::optional<RayCastHit2D> PhysicsWorld2D::RayCast(const glm::vec2& origin, const glm::vec2& translation, uint32_t layers, bool includeTriggers)
	{
		ST_PROFILE_FUNCTION();

		const bool valid = IsWithinQueryLimit(origin) && IsFinite(translation);
		ST_CORE_VERIFY(valid, "A ray cannot go from ({0}, {1}) by ({2}, {3})", origin.x, origin.y, translation.x, translation.y);
		if (!valid)
			return std::nullopt;

		// Only the part of the ray near the world can hit anything. Cutting off the rest keeps
		// the numbers as small as Box2D needs them, and with the origin near the world, the
		// part that is left is known precisely however long the ray is.
		const glm::dvec2 start(origin);
		const glm::dvec2 direction(translation);
		double first = 0.0;
		double last = 1.0;
		if (!ClipRay(start, direction, c_RayBound, first, last))
			return std::nullopt;
		const glm::vec2 clippedOrigin(start + direction * first);
		const glm::vec2 clippedTranslation(direction * (last - first));
		if (clippedTranslation.x == 0.0f && clippedTranslation.y == 0.0f)
			return std::nullopt;

		Data::RayQuery query;
		query.World = m_Data.get();
		query.IncludeTriggers = includeTriggers;
		const b2QueryFilter filter = { c_QueryBit, layers };
		b2World_CastRay(m_Data->WorldId, b2ToPos(ToBox2D(clippedOrigin)), ToBox2D(clippedTranslation), filter, Data::OnRayHit, &query);
		if (!query.Found)
			return std::nullopt;

		RayCastHit2D hit = query.Hit;
		hit.Distance = (float)((first + query.Fraction * (last - first)) * glm::length(direction));
		return hit;
	}

	std::vector<Entity> PhysicsWorld2D::OverlapPoint(const glm::vec2& point, uint32_t layers, bool includeTriggers)
	{
		ST_CORE_VERIFY(IsWithinQueryLimit(point), "A point at ({0}, {1}) is out of reach", point.x, point.y);
		if (!IsWithinQueryLimit(point))
			return {};
		const b2Vec2 center = b2Vec2_zero;
		return m_Data->Overlap(point, b2MakeProxy(&center, 1, 0.0f), layers, includeTriggers);
	}

	std::vector<Entity> PhysicsWorld2D::OverlapCircle(const glm::vec2& center, float radius, uint32_t layers, bool includeTriggers)
	{
		const bool valid = IsWithinQueryLimit(center) && radius >= 0.0f && radius <= QueryLimit;
		ST_CORE_VERIFY(valid, "A circle at ({0}, {1}) with a radius of {2} is out of reach", center.x, center.y, radius);
		if (!valid)
			return {};
		const b2Vec2 origin = b2Vec2_zero;
		return m_Data->Overlap(center, b2MakeProxy(&origin, 1, radius), layers, includeTriggers);
	}

	std::vector<Entity> PhysicsWorld2D::OverlapBox(const glm::vec2& center, const glm::vec2& size, float rotation, uint32_t layers, bool includeTriggers)
	{
		const bool sizeValid = size.x >= 0.0f && size.x <= QueryLimit && size.y >= 0.0f && size.y <= QueryLimit;
		const bool valid = IsWithinQueryLimit(center) && sizeValid && std::isfinite(rotation);
		ST_CORE_VERIFY(valid, "A box at ({0}, {1}) of ({2}, {3}) turned by {4} is out of reach", center.x, center.y, size.x, size.y, rotation);
		if (!valid)
			return {};

		const glm::vec2 halfX = glm::vec2(std::cos(rotation), std::sin(rotation)) * (0.5f * size.x);
		const glm::vec2 halfY = glm::vec2(-std::sin(rotation), std::cos(rotation)) * (0.5f * size.y);
		const b2Vec2 corners[4] = { ToBox2D(-halfX - halfY), ToBox2D(halfX - halfY), ToBox2D(halfX + halfY), ToBox2D(-halfX + halfY) };
		return m_Data->Overlap(center, b2MakeProxy(corners, 4, 0.0f), layers, includeTriggers);
	}

}
