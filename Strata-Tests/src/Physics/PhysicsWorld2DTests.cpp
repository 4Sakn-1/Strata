#include "TestUtils.h"

#include <Strata/Physics/PhysicsSettings.h>
#include <Strata/Physics/PhysicsWorld2D.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>
#include <vector>

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
	#include <xmmintrin.h>
#elif defined(_MSC_VER) && defined(_M_ARM64)
	#include <intrin.h>
#endif

using namespace Strata;
using namespace Strata::Tests;
using Catch::Approx;
using Catch::Matchers::ContainsSubstring;

namespace {

	constexpr float c_NotANumber = std::numeric_limits<float>::quiet_NaN();
	constexpr float c_Infinity = std::numeric_limits<float>::infinity();
	constexpr float c_Gravity = 9.81f;

	// Settings without gravity, for tests in which nothing but what they do moves the bodies.
	PhysicsSettings GetWeightlessSettings()
	{
		PhysicsSettings settings;
		settings.Gravity = { 0.0f, 0.0f };
		return settings;
	}

	Entity CreateAt(Scene& scene, std::string_view name, const glm::vec2& position, float rotation = 0.0f, const glm::vec2& scale = { 1.0f, 1.0f })
	{
		const Entity entity = scene.CreateEntity(name);
		TransformComponent& transform = entity.GetComponent<TransformComponent>();
		transform.Translation = { position.x, position.y, 0.0f };
		transform.Rotation = rotation;
		transform.Scale = scale;
		return entity;
	}

	// An entity with a body and a box collider.
	Entity CreateBox(Scene& scene, std::string_view name, const glm::vec2& position, const glm::vec2& size = { 1.0f, 1.0f }, RigidbodyType type = RigidbodyType::Dynamic)
	{
		const Entity entity = CreateAt(scene, name, position);
		entity.AddComponent<Rigidbody2DComponent>().Type = type;
		entity.AddComponent<BoxCollider2DComponent>().Size = size;
		return entity;
	}

	// A static floor, twenty units wide, whose top is at a height of 0.
	Entity CreateFloor(Scene& scene)
	{
		return CreateBox(scene, "Floor", { 0.0f, -0.5f }, { 20.0f, 1.0f }, RigidbodyType::Static);
	}

	// An entity with a collider and no body above it, which makes it a static body.
	template<typename Collider>
	Entity CreateStatic(Scene& scene, std::string_view name, const glm::vec2& position, const Collider& collider = {})
	{
		const Entity entity = CreateAt(scene, name, position);
		entity.AddComponent<Collider>() = collider;
		return entity;
	}

	BoxCollider2DComponent MakeBox(const glm::vec2& size)
	{
		BoxCollider2DComponent box;
		box.Size = size;
		return box;
	}

	BoxCollider2DComponent MakeTriggerBox(const glm::vec2& size)
	{
		BoxCollider2DComponent box = MakeBox(size);
		box.IsTrigger = true;
		return box;
	}

	void RunSteps(PhysicsWorld2D& physics, int count)
	{
		for (int step = 0; step < count; step++)
			physics.Step();
	}

	glm::vec2 GetPosition(Entity entity)
	{
		const glm::vec3& translation = entity.GetComponent<TransformComponent>().Translation;
		return { translation.x, translation.y };
	}

	glm::vec2 GetWorldPosition(Entity entity)
	{
		const glm::mat4 transform = entity.GetWorldTransform();
		return { transform[3].x, transform[3].y };
	}

	float GetRotation(Entity entity)
	{
		return entity.GetComponent<TransformComponent>().Rotation;
	}

	Rigidbody2DComponent& GetBody(Entity entity)
	{
		return entity.GetComponent<Rigidbody2DComponent>();
	}

	// The events of one type of the last step, in their order.
	std::vector<ContactEvent2D> GetEvents(const PhysicsWorld2D& physics, ContactEventType type)
	{
		std::vector<ContactEvent2D> events;
		for (const ContactEvent2D& event : physics.GetContactEvents())
			if (event.Type == type)
				events.push_back(event);
		return events;
	}

	// Runs steps and returns the events of all of them, in their order.
	std::vector<ContactEvent2D> CollectEvents(PhysicsWorld2D& physics, int steps)
	{
		std::vector<ContactEvent2D> events;
		for (int step = 0; step < steps; step++)
		{
			physics.Step();
			const std::vector<ContactEvent2D>& last = physics.GetContactEvents();
			events.insert(events.end(), last.begin(), last.end());
		}
		return events;
	}

	size_t CountEvents(const std::vector<ContactEvent2D>& events, ContactEventType type)
	{
		return (size_t)std::count_if(events.begin(), events.end(), [type](const ContactEvent2D& event) { return event.Type == type; });
	}

	// Whether there is an event of the type with the colliders of @p a and @p b, in this order.
	bool HasEvent(const std::vector<ContactEvent2D>& events, ContactEventType type, Entity a, Entity b)
	{
		return std::any_of(events.begin(), events.end(), [&](const ContactEvent2D& event)
		{
			return event.Type == type && event.ColliderA == a && event.ColliderB == b;
		});
	}

	bool Contains(const std::vector<Entity>& entities, Entity entity)
	{
		return std::find(entities.begin(), entities.end(), entity) != entities.end();
	}

	// How many colliders the physics makes of a collider on an entity of its own.
	template<typename Collider>
	size_t CountColliders(const Collider& collider, const glm::vec2& position = { 0.0f, 0.0f }, const glm::vec2& scale = { 1.0f, 1.0f })
	{
		Scene scene;
		const Entity entity = CreateAt(scene, "Collider", position, 0.0f, scale);
		entity.AddComponent<Collider>() = collider;
		const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
		REQUIRE(physics);
		return physics->GetColliderCount();
	}

	// The angle that turns one direction into another, counter-clockwise.
	float GetAngleBetween(const glm::vec2& from, const glm::vec2& to)
	{
		return std::atan2(from.x * to.y - from.y * to.x, glm::dot(from, to));
	}

	// Makes the thread flush floats too small for their exponent to zero while it lives,
	// which Box2D warns about when it makes a world. Processors without such a mode are
	// left alone; IsSupported says which it was.
	class ScopedDenormalFlush
	{
	public:
		ScopedDenormalFlush()
		{
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
			// Flush to zero and denormals are zero: bits 15 and 6 of the SSE control register.
			m_Saved = _mm_getcsr();
			_mm_setcsr((unsigned int)m_Saved | 0x8040u);
			m_Supported = true;
#elif defined(_MSC_VER) && defined(_M_ARM64)
			// Flush to zero: bit 24 of the floating-point control register.
			m_Saved = (uint64_t)_ReadStatusReg(ARM64_FPCR);
			_WriteStatusReg(ARM64_FPCR, (__int64)(m_Saved | (uint64_t(1) << 24)));
			m_Supported = true;
#elif defined(__aarch64__)
			uint64_t control = 0;
			__asm__ __volatile__("mrs %0, fpcr" : "=r"(control));
			m_Saved = control;
			control |= uint64_t(1) << 24;
			__asm__ __volatile__("msr fpcr, %0" : : "r"(control));
			m_Supported = true;
#endif
		}

		~ScopedDenormalFlush()
		{
			if (!m_Supported)
				return;
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
			_mm_setcsr((unsigned int)m_Saved);
#elif defined(_MSC_VER) && defined(_M_ARM64)
			_WriteStatusReg(ARM64_FPCR, (__int64)m_Saved);
#elif defined(__aarch64__)
			__asm__ __volatile__("msr fpcr, %0" : : "r"(m_Saved));
#endif
		}

		ScopedDenormalFlush(const ScopedDenormalFlush&) = delete;
		ScopedDenormalFlush& operator=(const ScopedDenormalFlush&) = delete;

		bool IsSupported() const { return m_Supported; }
	private:
		uint64_t m_Saved = 0;
		bool m_Supported = false;
	};

}

TEST_CASE("Physics worlds take on the bodies and colliders of their scene", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity box = CreateBox(scene, "Box", { 0.0f, 2.0f });
	const Entity wall = CreateAt(scene, "Wall", { 5.0f, 0.0f });
	wall.AddComponent<BoxCollider2DComponent>();
	wall.AddComponent<CircleCollider2DComponent>();
	wall.AddComponent<CapsuleCollider2DComponent>();
	CreateAt(scene, "Empty", { -5.0f, 0.0f }).AddComponent<Rigidbody2DComponent>();
	scene.CreateEntity("Plain");

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);

	// The box, the wall and the body without colliders; the wall has three.
	CHECK(physics->GetBodyCount() == 3);
	CHECK(physics->GetColliderCount() == 4);
	CHECK(physics->GetStepCount() == 0);
	CHECK(physics->GetFixedTimestep() == 1.0f / 60.0f);
	CHECK(physics->GetGravity() == glm::vec2(0.0f, -c_Gravity));
	CHECK(physics->GetSettings().SubSteps == PhysicsSettings().SubSteps);
	CHECK(physics->GetContactEvents().empty());

	// Nothing moves before the first step.
	CHECK(GetPosition(box) == glm::vec2(0.0f, 2.0f));

	physics->Step();
	CHECK(physics->GetStepCount() == 1);
	CHECK(GetPosition(box).y < 2.0f);
	CHECK(GetPosition(wall) == glm::vec2(5.0f, 0.0f));
}

TEST_CASE("Physics settings out of range are not used", "[physics][physicsworld2d]")
{
	Scene scene;

	SECTION("the limits themselves are in range")
	{
		PhysicsSettings settings;
		settings.StepsPerSecond = PhysicsSettings::StepsPerSecondLimit;
		settings.SubSteps = PhysicsSettings::SubStepsLimit;
		settings.MaxStepsPerFrame = PhysicsSettings::StepsPerFrameLimit;
		const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, settings);
		REQUIRE(physics);
		CHECK(physics->GetFixedTimestep() == 1.0f / 1000.0f);
		CHECK(physics->GetSettings().SubSteps == PhysicsSettings::SubStepsLimit);
		CHECK(physics->GetSettings().MaxStepsPerFrame == PhysicsSettings::StepsPerFrameLimit);
	}

	SECTION("values beyond them are mistakes of the caller")
	{
		const auto check = [&scene](auto change)
		{
			PhysicsSettings settings;
			change(settings);
			CHECK_THROWS_AS(PhysicsWorld2D::Create(scene, settings), AssertionException);
		};
		check([](PhysicsSettings& settings) { settings.StepsPerSecond = 0; });
		check([](PhysicsSettings& settings) { settings.StepsPerSecond = PhysicsSettings::StepsPerSecondLimit + 1; });
		check([](PhysicsSettings& settings) { settings.SubSteps = 0; });
		check([](PhysicsSettings& settings) { settings.SubSteps = PhysicsSettings::SubStepsLimit + 1; });
		check([](PhysicsSettings& settings) { settings.MaxStepsPerFrame = 0; });
		check([](PhysicsSettings& settings) { settings.MaxStepsPerFrame = PhysicsSettings::StepsPerFrameLimit + 1; });
		check([](PhysicsSettings& settings) { settings.Gravity = { c_NotANumber, 0.0f }; });
		check([](PhysicsSettings& settings) { settings.Gravity = { 0.0f, -c_Infinity }; });
	}

	SECTION("strong gravity is limited")
	{
		PhysicsSettings settings;
		settings.Gravity = { 1.0e9f, -1.0e30f };
		const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, settings);
		REQUIRE(physics);
		CHECK(physics->GetGravity() == glm::vec2(PhysicsWorld2D::GravityLimit, -PhysicsWorld2D::GravityLimit));
		CHECK(physics->GetSettings().Gravity == physics->GetGravity());
	}
}

TEST_CASE("Dynamic bodies fall, static ones stay and kinematic ones keep moving", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity falling = CreateBox(scene, "Falling", { 0.0f, 10.0f });
	const Entity fixed = CreateBox(scene, "Fixed", { 5.0f, 10.0f }, { 1.0f, 1.0f }, RigidbodyType::Static);
	const Entity carried = CreateBox(scene, "Carried", { -5.0f, 10.0f }, { 1.0f, 1.0f }, RigidbodyType::Kinematic);
	GetBody(carried).LinearVelocity = { 2.0f, 0.0f };

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	RunSteps(*physics, 60);

	// A second of falling. Box2D moves bodies in small steps, which takes them a little
	// further than the exact half of gravity times the time squared: a hundredth of a unit
	// in a second with four parts to each of sixty steps.
	CHECK(GetPosition(falling).x == 0.0f);
	CHECK(GetPosition(falling).y == Approx(10.0f - 0.5f * c_Gravity).margin(0.05f));
	CHECK(GetBody(falling).LinearVelocity.x == 0.0f);
	CHECK(GetBody(falling).LinearVelocity.y == Approx(-c_Gravity).margin(1e-3f));
	CHECK(GetRotation(falling) == 0.0f);

	CHECK(GetPosition(fixed) == glm::vec2(5.0f, 10.0f));
	CHECK(GetBody(fixed).LinearVelocity == glm::vec2(0.0f));

	CHECK(GetPosition(carried).x == Approx(-3.0f).margin(1e-4f));
	CHECK(GetPosition(carried).y == 10.0f);
	CHECK(GetBody(carried).LinearVelocity == glm::vec2(2.0f, 0.0f));
}

TEST_CASE("Kinematic bodies that are moved carry what lies on them, and arrive where they were put", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity platform = CreateBox(scene, "Platform", { 0.0f, 0.0f }, { 6.0f, 1.0f }, RigidbodyType::Kinematic);
	const Entity crate = CreateBox(scene, "Crate", { 0.0f, 1.0f });

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	// The crate settles on the platform first.
	RunSteps(*physics, 30);
	REQUIRE(GetPosition(crate).x == Approx(0.0f).margin(1e-4f));

	// The platform is moved a unit a second, a step at a time, as a script moves it.
	const float step = physics->GetFixedTimestep();
	float x = 0.0f;
	for (int index = 0; index < 120; index++)
	{
		x += step;
		platform.GetComponent<TransformComponent>().Translation.x = x;
		physics->Step();
		// It ends every step exactly where it was put, with the velocity of its component.
		REQUIRE(GetPosition(platform) == glm::vec2(x, 0.0f));
		REQUIRE(GetBody(platform).LinearVelocity == glm::vec2(0.0f));
	}

	// Friction takes the crate along. It starts at rest and gains speed at the friction of the
	// two boxes (the root of the product of theirs, 0.6) times gravity, so it falls behind by
	// the square of the speed over twice that acceleration until it moves as fast. Box2D gives
	// it that speed in steps, which leaves it up to a step of the platform from there.
	const float behind = 1.0f / (2.0f * 0.6f * c_Gravity);
	CHECK(GetPosition(crate).x == Approx(x - behind).margin(step));
	CHECK(GetBody(crate).LinearVelocity.x == Approx(1.0f).margin(0.01f));
}

TEST_CASE("Kinematic bodies that are moved push what is in their way", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity pusher = CreateBox(scene, "Pusher", { 0.0f, 0.0f }, { 1.0f, 1.0f }, RigidbodyType::Kinematic);
	const Entity puck = CreateBox(scene, "Puck", { 1.5f, 0.0f });

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);
	const float step = physics->GetFixedTimestep();
	float x = 0.0f;
	for (int index = 0; index < 60; index++)
	{
		x += 3.0f * step;
		pusher.GetComponent<TransformComponent>().Translation.x = x;
		physics->Step();
	}

	// The pusher has moved as fast as three units a second against the puck, which takes on
	// that speed, as from a body that moves, and is not only shoved aside.
	CHECK(GetPosition(pusher).x == x);
	CHECK(GetBody(puck).LinearVelocity.x >= 3.0f);
	CHECK(GetPosition(puck).x > x + 1.0f - 0.01f);
}

TEST_CASE("Kinematic bodies keep their own velocity, and jump where moves are faster than any body", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity carried = CreateBox(scene, "Carried", { 0.0f, 0.0f }, { 1.0f, 1.0f }, RigidbodyType::Kinematic);
	GetBody(carried).LinearVelocity = { 0.5f, 0.0f };
	GetBody(carried).AngularVelocity = 1.0f;

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);
	const float step = physics->GetFixedTimestep();

	// A move takes the place of the velocity for one step, which comes back afterwards.
	TransformComponent& transform = carried.GetComponent<TransformComponent>();
	transform.Translation = { 0.1f, 0.2f, 0.0f };
	transform.Rotation = 0.0f;
	physics->Step();
	CHECK(GetPosition(carried) == glm::vec2(0.1f, 0.2f));
	CHECK(GetRotation(carried) == 0.0f);
	CHECK(GetBody(carried).LinearVelocity == glm::vec2(0.5f, 0.0f));
	CHECK(GetBody(carried).AngularVelocity == 1.0f);
	physics->Step();
	CHECK(GetPosition(carried).x == Approx(0.1f + 0.5f * step).margin(1e-5f));
	CHECK(GetPosition(carried).y == Approx(0.2f).margin(1e-5f));
	CHECK(GetRotation(carried) == Approx(step).margin(1e-5f));

	// Further than MaxSpeed takes a body in a step, it is put there at once, and pushes
	// nothing it lands next to.
	const Entity bystander = CreateBox(scene, "Bystander", { 100.0f, 1.0f });
	physics->Step();
	transform.Translation = { 100.0f, 0.0f, 0.0f };
	physics->Step();
	CHECK(GetPosition(carried).x == Approx(100.0f + 0.5f * step).margin(1e-4f));
	CHECK(glm::length(GetBody(bystander).LinearVelocity) < 1.0f);
	CHECK(GetBody(carried).LinearVelocity == glm::vec2(0.5f, 0.0f));
}

TEST_CASE("Bodies come to rest on each other", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity floor = CreateFloor(scene);
	const Entity box = CreateBox(scene, "Box", { 0.0f, 3.0f });

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	const std::vector<ContactEvent2D> landing = CollectEvents(*physics, 120);
	REQUIRE(landing.size() == 1);
	CHECK(landing[0].Type == ContactEventType::CollisionBegin);

	// Box2D lets bodies at rest sink into each other by a few thousandths of a unit. It takes
	// the two corners on the floor one after the other, which shifts and turns a box that
	// lands hard by about as much before it settles.
	const glm::vec2 rest = GetPosition(box);
	const float restRotation = GetRotation(box);
	CHECK(rest.y == Approx(0.5f).margin(0.01f));
	CHECK(std::abs(rest.x) < 0.01f);
	CHECK(std::abs(restRotation) < 0.001f);
	// Asleep by now.
	CHECK(GetBody(box).LinearVelocity == glm::vec2(0.0f));
	CHECK(GetBody(box).AngularVelocity == 0.0f);

	// At rest, it stays where it is.
	CHECK(CollectEvents(*physics, 60).empty());
	CHECK(GetPosition(box) == rest);
	CHECK(GetRotation(box) == restRotation);
	CHECK(GetPosition(floor) == glm::vec2(0.0f, -0.5f));
}

TEST_CASE("Colliders hold on to what slides along them and bounce off what hits them", "[physics][physicsworld2d]")
{
	Scene scene;
	CreateFloor(scene);

	SECTION("friction")
	{
		// Boxes that slide along the floor at two units per second, far enough apart not to
		// meet.
		const auto slide = [&scene](std::string_view name, float x, float friction)
		{
			const Entity box = CreateBox(scene, name, { x, 0.5f });
			box.GetComponent<BoxCollider2DComponent>().Friction = friction;
			GetBody(box).LinearVelocity = { 2.0f, 0.0f };
			return box;
		};
		const Entity rough = slide("Rough", -8.0f, 0.6f);
		const Entity smooth = slide("Smooth", -2.0f, 0.0f);
		const Entity negative = slide("Negative", 4.0f, -1.0f);

		const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
		REQUIRE(physics);
		RunSteps(*physics, 60);

		// With the floor's 0.6, the rough box slows down by about six units per second in
		// every second: it stops after a third of a unit. Friction meets friction as the
		// square root of their product, so nothing holds on to a box with none, or with less.
		CHECK(GetBody(rough).LinearVelocity.x == Approx(0.0f).margin(1e-3f));
		CHECK(GetPosition(rough).x == Approx(-8.0f + 2.0f * 2.0f / (2.0f * 0.6f * c_Gravity)).margin(0.05f));
		CHECK(GetBody(smooth).LinearVelocity.x == Approx(2.0f).margin(1e-3f));
		CHECK(GetPosition(smooth).x == Approx(0.0f).margin(1e-3f));
		CHECK(GetBody(negative).LinearVelocity.x == Approx(2.0f).margin(1e-3f));
		CHECK(GetPosition(negative).x == Approx(6.0f).margin(1e-3f));
	}

	SECTION("restitution")
	{
		// Balls that fall onto the floor from two and a half units above it.
		const auto drop = [&scene](std::string_view name, float x, float restitution)
		{
			const Entity ball = CreateAt(scene, name, { x, 3.0f });
			ball.AddComponent<Rigidbody2DComponent>();
			ball.AddComponent<CircleCollider2DComponent>().Restitution = restitution;
			return ball;
		};
		const Entity bouncy = drop("Bouncy", -6.0f, 1.0f);
		const Entity dull = drop("Dull", 0.0f, 0.0f);
		const Entity negative = drop("Negative", 6.0f, -1.0f);

		const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
		REQUIRE(physics);

		// All three hit the floor in the same step, at the speed of a fall of two and a half
		// units as far as steps of a sixtieth of a second tell.
		float impact = 0.0f;
		for (int step = 0; step < 120 && physics->GetContactEvents().empty(); step++)
		{
			impact = GetBody(bouncy).LinearVelocity.y;
			physics->Step();
		}
		REQUIRE(GetEvents(*physics, ContactEventType::CollisionBegin).size() == 3);
		CHECK(impact == Approx(-std::sqrt(2.0f * c_Gravity * 2.5f)).margin(c_Gravity / 60.0f));

		// Two colliders bounce as much as the bouncier one: the ball leaves the floor as fast as
		// it hit it. The others stop, but for Box2D pushing them out of the floor they sank into.
		CHECK(GetBody(bouncy).LinearVelocity.y == Approx(-impact).margin(1e-3f));
		for (const Entity ball : { dull, negative })
			CHECK(std::abs(GetBody(ball).LinearVelocity.y) < 0.1f);
	}
}

TEST_CASE("Changes to Rigidbody2DComponent take effect at the next step", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity box = CreateBox(scene, "Box", { 0.0f, 0.0f });

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);
	physics->Step();
	REQUIRE(GetPosition(box) == glm::vec2(0.0f));

	SECTION("velocities")
	{
		GetBody(box).LinearVelocity = { 3.0f, -6.0f };
		GetBody(box).AngularVelocity = 1.5f;
		physics->Step();

		CHECK(GetPosition(box).x == Approx(3.0f / 60.0f).margin(1e-6f));
		CHECK(GetPosition(box).y == Approx(-6.0f / 60.0f).margin(1e-6f));
		CHECK(GetRotation(box) == Approx(1.5f / 60.0f).margin(1e-5f));
		CHECK(GetBody(box).LinearVelocity == glm::vec2(3.0f, -6.0f));
		CHECK(GetBody(box).AngularVelocity == 1.5f);
	}

	SECTION("damping")
	{
		Rigidbody2DComponent& body = GetBody(box);
		body.LinearVelocity = { 10.0f, 0.0f };
		body.AngularVelocity = 10.0f;
		body.LinearDamping = 5.0f;
		body.AngularDamping = 5.0f;
		body.AllowSleep = false;
		RunSteps(*physics, 60);

		// Damping of five takes a velocity to less than a hundredth in a second.
		CHECK(GetBody(box).LinearVelocity.x > 0.0f);
		CHECK(GetBody(box).LinearVelocity.x < 0.1f);
		CHECK(GetBody(box).AngularVelocity > 0.0f);
		CHECK(GetBody(box).AngularVelocity < 0.1f);
	}

	SECTION("damping below 0")
	{
		Rigidbody2DComponent& body = GetBody(box);
		body.LinearVelocity = { 10.0f, 0.0f };
		body.AngularVelocity = 10.0f;
		body.LinearDamping = -5.0f;
		body.AngularDamping = -5.0f;
		RunSteps(*physics, 60);

		// It counts as none.
		CHECK(GetBody(box).LinearVelocity == glm::vec2(10.0f, 0.0f));
		CHECK(GetBody(box).AngularVelocity == 10.0f);
	}

	SECTION("the type")
	{
		GetBody(box).LinearVelocity = { 1.0f, 0.0f };
		physics->Step();
		GetBody(box).Type = RigidbodyType::Static;
		physics->Step();
		const glm::vec2 stopped = GetPosition(box);
		RunSteps(*physics, 10);
		CHECK(GetPosition(box) == stopped);
		CHECK(physics->GetMass(box) == 0.0f);

		// Dynamic again, it moves on with the velocity in its component.
		GetBody(box).Type = RigidbodyType::Dynamic;
		physics->Step();
		CHECK(GetPosition(box).x == Approx(stopped.x + 1.0f / 60.0f).margin(1e-6f));
		CHECK(physics->GetMass(box) == Approx(1.0f));
	}

	SECTION("fixed rotation")
	{
		GetBody(box).FixedRotation = true;
		GetBody(box).AngularVelocity = 3.0f;
		RunSteps(*physics, 10);
		CHECK(GetRotation(box) == 0.0f);
		CHECK(GetBody(box).AngularVelocity == 0.0f);

		physics->ApplyAngularImpulse(box, 5.0f);
		physics->ApplyTorque(box, 5.0f);
		physics->ApplyImpulseAtPoint(box, { 0.0f, 1.0f }, { 0.5f, 0.0f });
		physics->Step();
		CHECK(GetRotation(box) == 0.0f);
		CHECK(GetBody(box).LinearVelocity.y == Approx(1.0f));
		CHECK(physics->GetMass(box) == Approx(1.0f));

		// Free again, it turns.
		GetBody(box).FixedRotation = false;
		GetBody(box).AngularVelocity = 3.0f;
		physics->Step();
		CHECK(GetRotation(box) == Approx(3.0f / 60.0f).margin(1e-5f));
	}
}

TEST_CASE("Gravity pulls bodies as much as their gravity scale says", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity normal = CreateBox(scene, "Normal", { -4.0f, 0.0f });
	const Entity floating = CreateBox(scene, "Floating", { 0.0f, 0.0f });
	GetBody(floating).GravityScale = 0.0f;
	const Entity rising = CreateBox(scene, "Rising", { 4.0f, 0.0f });
	GetBody(rising).GravityScale = -2.0f;

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	RunSteps(*physics, 30);

	CHECK(GetBody(normal).LinearVelocity.y == Approx(-0.5f * c_Gravity).margin(1e-3f));
	CHECK(GetPosition(floating) == glm::vec2(0.0f));
	CHECK(GetBody(rising).LinearVelocity.y == Approx(c_Gravity).margin(1e-3f));

	SECTION("gravity can change")
	{
		physics->SetGravity({ 3.0f, 0.0f });
		CHECK(physics->GetGravity() == glm::vec2(3.0f, 0.0f));
		physics->Step();

		CHECK(GetBody(normal).LinearVelocity.x == Approx(3.0f / 60.0f).margin(1e-5f));
		CHECK(GetBody(normal).LinearVelocity.y == Approx(-0.5f * c_Gravity).margin(1e-3f));
		CHECK(GetBody(floating).LinearVelocity == glm::vec2(0.0f));
		CHECK(GetBody(rising).LinearVelocity.x == Approx(-6.0f / 60.0f).margin(1e-5f));
	}

	SECTION("strong gravity is limited")
	{
		physics->SetGravity({ -1.0e20f, 1.0e20f });
		CHECK(physics->GetGravity() == glm::vec2(-PhysicsWorld2D::GravityLimit, PhysicsWorld2D::GravityLimit));
	}

	SECTION("gravity has to be finite")
	{
		CHECK_THROWS_AS(physics->SetGravity({ c_NotANumber, 0.0f }), AssertionException);
		CHECK_THROWS_AS(physics->SetGravity({ 0.0f, c_Infinity }), AssertionException);
		CHECK(physics->GetGravity() == glm::vec2(0.0f, -c_Gravity));
	}
}

TEST_CASE("Bodies that may sleep stop when they hardly move", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity sleeper = CreateBox(scene, "Sleeper", { 0.0f, 0.0f });
	const Entity waker = CreateBox(scene, "Waker", { 0.0f, 5.0f });
	GetBody(waker).AllowSleep = false;
	GetBody(sleeper).LinearVelocity = { 0.01f, 0.0f };
	GetBody(waker).LinearVelocity = { 0.01f, 0.0f };

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);
	RunSteps(*physics, 120);

	// Box2D puts bodies to sleep that move slower than a few hundredths of a unit per second
	// for half a second.
	CHECK(GetPosition(waker).x == Approx(0.02f).margin(1e-5f));
	CHECK(GetBody(waker).LinearVelocity == glm::vec2(0.01f, 0.0f));
	CHECK(GetPosition(sleeper).x < 0.01f);
	CHECK(GetBody(sleeper).LinearVelocity == glm::vec2(0.0f));
}

TEST_CASE("Bullets do not pass through what they hit", "[physics][physicsworld2d]")
{
	Scene scene;
	const auto shoot = [&scene](float height, bool bullet)
	{
		CreateBox(scene, "Wall", { 5.0f, height }, { 0.1f, 2.0f });
		const Entity shot = CreateAt(scene, "Shot", { 0.0f, height });
		Rigidbody2DComponent& body = shot.AddComponent<Rigidbody2DComponent>();
		body.LinearVelocity = { PhysicsWorld2D::MaxSpeed, 0.0f };
		body.Bullet = bullet;
		shot.AddComponent<CircleCollider2DComponent>().Radius = 0.05f;
		return shot;
	};
	const Entity bullet = shoot(10.0f, true);
	const Entity pellet = shoot(-10.0f, false);

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);
	physics->Step();

	// In a step both go further than the wall is thick. Only the bullet is stopped by it.
	CHECK(GetPosition(bullet).x < 5.0f);
	CHECK(GetPosition(pellet).x > 5.0f);
}

TEST_CASE("Bodies are put where their transforms are changed to", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity box = CreateBox(scene, "Box", { 0.0f, 0.0f });
	box.GetComponent<TransformComponent>().Translation.z = 3.0f;
	GetBody(box).LinearVelocity = { 6.0f, 0.0f };

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);
	physics->Step();
	CHECK(GetPosition(box).x == Approx(0.1f).margin(1e-6f));

	TransformComponent& transform = box.GetComponent<TransformComponent>();
	transform.Translation = { 10.0f, 5.0f, 2.0f };
	transform.Rotation = 0.5f;
	physics->Step();

	// The body goes on from there, as fast as it went before.
	CHECK(GetPosition(box).x == Approx(10.1f).margin(1e-5f));
	CHECK(GetPosition(box).y == Approx(5.0f).margin(1e-6f));
	CHECK(GetRotation(box) == Approx(0.5f).margin(1e-6f));
	CHECK(GetBody(box).LinearVelocity == glm::vec2(6.0f, 0.0f));
	// Depth plays no part in the physics.
	CHECK(box.GetComponent<TransformComponent>().Translation.z == 2.0f);

	CHECK(Contains(physics->OverlapPoint({ 10.1f, 5.0f }), box));
	CHECK(physics->OverlapPoint({ 0.1f, 0.0f }).empty());
}

TEST_CASE("Rotations are written back within half a turn either way", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity spinner = CreateBox(scene, "Spinner", { 0.0f, 0.0f });
	GetBody(spinner).AngularVelocity = 10.0f;

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);

	// Three turns and a bit.
	float largest = 0.0f;
	bool wentAround = false;
	for (int step = 0; step < 120; step++)
	{
		physics->Step();
		largest = std::max(largest, std::abs(GetRotation(spinner)));
		wentAround = wentAround || GetRotation(spinner) < 0.0f;
	}
	CHECK(largest <= glm::pi<float>());
	CHECK(wentAround);
	CHECK(GetBody(spinner).AngularVelocity == Approx(10.0f));
}

TEST_CASE("The colliders of the entities below a body are part of it", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity floor = CreateFloor(scene);
	const Entity body = CreateAt(scene, "Body", { 0.0f, 3.0f });
	body.AddComponent<Rigidbody2DComponent>();
	const Entity left = CreateAt(scene, "Left", { -1.0f, 0.0f });
	left.SetParent(body, false);
	left.AddComponent<BoxCollider2DComponent>();
	const Entity right = CreateAt(scene, "Right", { 1.0f, 0.0f });
	right.SetParent(body, false);
	right.AddComponent<CircleCollider2DComponent>();
	const Entity top = CreateAt(scene, "Top", { 0.0f, 1.0f });
	top.SetParent(right, false);
	top.AddComponent<BoxCollider2DComponent>();

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	CHECK(physics->GetBodyCount() == 2);
	CHECK(physics->GetColliderCount() == 4);
	CHECK(physics->GetMass(body) == Approx(2.0f + 0.25f * glm::pi<float>()));

	const std::vector<ContactEvent2D> events = CollectEvents(*physics, 180);

	// The body lands on its box and its circle, and the entities below it keep their places.
	CHECK(GetPosition(body).y == Approx(0.5f).margin(0.01f));
	CHECK(GetPosition(left) == glm::vec2(-1.0f, 0.0f));
	CHECK(GetPosition(right) == glm::vec2(1.0f, 0.0f));
	CHECK(GetPosition(top) == glm::vec2(0.0f, 1.0f));

	// Contacts name the entities of the colliders and of the body.
	bool leftTouched = false;
	bool rightTouched = false;
	for (const ContactEvent2D& event : events)
	{
		REQUIRE(event.Type == ContactEventType::CollisionBegin);
		const bool floorFirst = event.ColliderA == floor;
		const Entity collider = floorFirst ? event.ColliderB : event.ColliderA;
		CHECK((floorFirst ? event.BodyA : event.BodyB) == floor);
		CHECK((floorFirst ? event.BodyB : event.BodyA) == body);
		leftTouched = leftTouched || collider == left;
		rightTouched = rightTouched || collider == right;
		CHECK((collider == left || collider == right));
	}
	CHECK(leftTouched);
	CHECK(rightTouched);
}

TEST_CASE("Colliders with no body above them are static bodies of their own", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity ground = CreateStatic(scene, "Ground", { 0.0f, -0.5f }, MakeBox({ 20.0f, 1.0f }));
	const Entity box = CreateBox(scene, "Box", { 0.0f, 2.0f });

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	CHECK(physics->GetBodyCount() == 2);
	RunSteps(*physics, 120);
	CHECK(GetPosition(box).y == Approx(0.5f).margin(0.01f));
	CHECK(GetPosition(ground) == glm::vec2(0.0f, -0.5f));

	SECTION("a body given to them makes them move")
	{
		ground.AddComponent<Rigidbody2DComponent>();
		RunSteps(*physics, 30);
		CHECK(physics->GetBodyCount() == 2);
		CHECK(GetPosition(ground).y < -1.0f);
	}

	SECTION("they become part of a body put above them")
	{
		const Entity holder = CreateAt(scene, "Holder", { 0.0f, 0.0f });
		holder.AddComponent<Rigidbody2DComponent>().Type = RigidbodyType::Kinematic;
		GetBody(holder).LinearVelocity = { 1.0f, 0.0f };
		ground.SetParent(holder);

		// The box goes on touching the ground, now part of another body.
		const std::vector<ContactEvent2D> events = CollectEvents(*physics, 60);
		CHECK(events.empty());
		CHECK(physics->GetBodyCount() == 2);
		CHECK(GetPosition(holder).x == Approx(1.0f).margin(1e-4f));
		CHECK(GetPosition(ground) == glm::vec2(0.0f, -0.5f));
		CHECK(GetWorldPosition(ground).x == Approx(1.0f).margin(1e-4f));
	}
}

TEST_CASE("Bodies below other bodies keep their own places in the world", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity carrier = CreateBox(scene, "Carrier", { 0.0f, 0.0f }, { 1.0f, 1.0f }, RigidbodyType::Kinematic);
	GetBody(carrier).LinearVelocity = { 1.0f, 0.0f };
	const Entity rider = CreateBox(scene, "Rider", { 0.0f, 2.0f });
	rider.SetParent(carrier, false);

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);
	CHECK(physics->GetBodyCount() == 2);
	CHECK(physics->GetColliderCount() == 2);
	RunSteps(*physics, 60);

	CHECK(GetPosition(carrier).x == Approx(1.0f).margin(1e-4f));
	CHECK(GetWorldPosition(rider).x == Approx(0.0f).margin(1e-4f));
	CHECK(GetWorldPosition(rider).y == Approx(2.0f).margin(1e-4f));
	CHECK(GetPosition(rider).x == Approx(-1.0f).margin(1e-4f));

	// Moved with its entity, the rider's body goes along.
	GetBody(rider).LinearVelocity = { 0.0f, 1.0f };
	physics->Step();
	CHECK(GetWorldPosition(rider).x == Approx(0.0f).margin(1e-4f));
	CHECK(GetWorldPosition(rider).y == Approx(2.0f + 1.0f / 60.0f).margin(1e-4f));
}

TEST_CASE("Transforms are written back under parents that are turned, stretched and mirrored", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity parent = CreateAt(scene, "Parent", { 3.0f, 1.0f }, 0.6f, { -2.0f, 0.5f });
	const Entity child = CreateAt(scene, "Child", { 1.0f, 2.0f }, 0.3f, { 1.5f, -1.0f });
	child.SetParent(parent, false);
	child.AddComponent<Rigidbody2DComponent>();
	child.AddComponent<BoxCollider2DComponent>();

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);
	const glm::mat4 before = child.GetWorldTransform();
	GetBody(child).LinearVelocity = { 2.0f, -1.0f };
	GetBody(child).AngularVelocity = 0.9f;
	physics->Step();
	const glm::mat4 after = child.GetWorldTransform();

	// The origin of the child went with the velocity, and its X axis turned with the
	// angular velocity, in the world.
	CHECK(after[3].x == Approx(before[3].x + 2.0f / 60.0f).margin(1e-4f));
	CHECK(after[3].y == Approx(before[3].y - 1.0f / 60.0f).margin(1e-4f));
	const glm::vec2 axisBefore = glm::normalize(glm::vec2(before[0]));
	const glm::vec2 axisAfter = glm::normalize(glm::vec2(after[0]));
	CHECK(GetAngleBetween(axisBefore, axisAfter) == Approx(0.9f / 60.0f).margin(1e-5f));

	// What the child has of its own, and its parent, are as they were.
	CHECK(child.GetComponent<TransformComponent>().Scale == glm::vec2(1.5f, -1.0f));
	CHECK(GetPosition(parent) == glm::vec2(3.0f, 1.0f));
	CHECK(GetRotation(parent) == 0.6f);
	CHECK(GetBody(child).LinearVelocity.x == Approx(2.0f));
	CHECK(GetBody(child).AngularVelocity == Approx(0.9f));

	// The body follows on in the next steps.
	RunSteps(*physics, 59);
	const glm::mat4 later = child.GetWorldTransform();
	CHECK(later[3].x == Approx(before[3].x + 2.0f).margin(1e-3f));
	CHECK(later[3].y == Approx(before[3].y - 1.0f).margin(1e-3f));
	CHECK(GetAngleBetween(axisBefore, glm::normalize(glm::vec2(later[0]))) == Approx(0.9f).margin(1e-3f));
}

TEST_CASE("Colliders below stretched parents change their shape as their bodies turn", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity parent = CreateAt(scene, "Parent", { 0.0f, 0.0f }, 0.0f, { 2.0f, 1.0f });
	const Entity child = CreateAt(scene, "Child", { 0.0f, 0.0f });
	child.SetParent(parent, false);
	child.AddComponent<Rigidbody2DComponent>().Type = RigidbodyType::Kinematic;
	child.AddComponent<BoxCollider2DComponent>().Size = { 1.0f, 0.5f };
	GetBody(child).AngularVelocity = 0.5f * glm::pi<float>();

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	// Two units wide and half a unit high in the world.
	CHECK(Contains(physics->OverlapPoint({ 0.9f, 0.0f }), child));
	CHECK(physics->OverlapPoint({ 0.0f, 0.4f }).empty());

	// Turned upright, the box is as wide as it is high in the world: the parent stretches
	// what is its height now.
	RunSteps(*physics, 60);
	CHECK(GetRotation(child) == Approx(0.5f * glm::pi<float>()).margin(1e-3f));
	CHECK(Contains(physics->OverlapPoint({ 0.45f, 0.45f }), child));
	CHECK(Contains(physics->OverlapPoint({ -0.45f, -0.45f }), child));
	CHECK(physics->OverlapPoint({ 0.0f, 0.9f }).empty());
	CHECK(physics->OverlapPoint({ 0.9f, 0.0f }).empty());
}

TEST_CASE("Scaling an entity scales its colliders", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity box = CreateAt(scene, "Box", { 0.0f, 0.0f }, 0.0f, { 2.0f, 1.0f });
	box.AddComponent<BoxCollider2DComponent>();
	const Entity ball = CreateAt(scene, "Ball", { 10.0f, 0.0f }, 0.0f, { 1.0f, 3.0f });
	ball.AddComponent<CircleCollider2DComponent>();
	const Entity pill = CreateAt(scene, "Pill", { -10.0f, 0.0f }, 0.0f, { 4.0f, 1.0f });
	pill.AddComponent<CapsuleCollider2DComponent>();
	const Entity mirrored = CreateAt(scene, "Mirrored", { 0.0f, 10.0f }, 0.0f, { -1.0f, 1.0f });
	mirrored.AddComponent<BoxCollider2DComponent>().Offset = { 1.0f, 0.0f };

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);

	// The box is two units wide and one high.
	CHECK(Contains(physics->OverlapPoint({ 0.9f, 0.0f }), box));
	CHECK(physics->OverlapPoint({ 0.0f, 0.6f }).empty());
	// A circle cannot be stretched: it takes the larger scale.
	CHECK(Contains(physics->OverlapPoint({ 11.4f, 0.0f }), ball));
	CHECK(Contains(physics->OverlapPoint({ 10.0f, 1.4f }), ball));
	CHECK(physics->OverlapPoint({ 10.0f, 1.6f }).empty());
	// The capsule turns on its side, two units long with ends half a unit around.
	CHECK(Contains(physics->OverlapPoint({ -9.05f, 0.0f }), pill));
	CHECK(Contains(physics->OverlapPoint({ -10.0f, 0.45f }), pill));
	CHECK(physics->OverlapPoint({ -9.1f, 0.45f }).empty());
	// Mirrored, the offset goes the other way.
	CHECK(Contains(physics->OverlapPoint({ -1.0f, 10.0f }), mirrored));
	CHECK(physics->OverlapPoint({ 1.0f, 10.0f }).empty());

	box.GetComponent<TransformComponent>().Scale = { 1.0f, 1.0f };
	physics->Step();
	CHECK(physics->OverlapPoint({ 0.9f, 0.0f }).empty());
	CHECK(Contains(physics->OverlapPoint({ 0.4f, 0.0f }), box));
}

TEST_CASE("Triggers tell what enters and leaves them", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity zone = CreateStatic(scene, "Zone", { 0.0f, 0.0f }, MakeTriggerBox({ 4.0f, 1.0f }));
	const Entity ball = CreateAt(scene, "Ball", { 0.0f, 3.0f });
	ball.AddComponent<Rigidbody2DComponent>();
	ball.AddComponent<CircleCollider2DComponent>();

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	const std::vector<ContactEvent2D> events = CollectEvents(*physics, 90);

	// The ball falls through the trigger.
	CHECK(GetPosition(ball).y < -1.0f);
	REQUIRE(events.size() == 2);
	CHECK(events[0].Type == ContactEventType::TriggerBegin);
	CHECK(events[1].Type == ContactEventType::TriggerEnd);
	for (const ContactEvent2D& event : events)
	{
		CHECK(event.ColliderA == zone);
		CHECK(event.ColliderB == ball);
		CHECK(event.BodyA == zone);
		CHECK(event.BodyB == ball);
		CHECK(event.Point == glm::vec2(0.0f));
		CHECK(event.Normal == glm::vec2(0.0f));
	}
}

TEST_CASE("Triggers find other triggers and static colliders", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity first = CreateStatic(scene, "First", { 0.0f, 0.0f }, MakeTriggerBox({ 1.0f, 1.0f }));
	CircleCollider2DComponent circle;
	circle.IsTrigger = true;
	const Entity second = CreateStatic(scene, "Second", { 0.6f, 0.0f }, circle);
	const Entity block = CreateStatic(scene, "Block", { -0.8f, 0.0f }, MakeBox({ 1.0f, 1.0f }));

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	physics->Step();

	// Each of two triggers finds the other. Nothing collides: triggers collide with nothing,
	// and static bodies not with each other.
	const std::vector<ContactEvent2D>& events = physics->GetContactEvents();
	CHECK(events.size() == 3);
	CHECK(HasEvent(events, ContactEventType::TriggerBegin, first, second));
	CHECK(HasEvent(events, ContactEventType::TriggerBegin, second, first));
	CHECK(HasEvent(events, ContactEventType::TriggerBegin, first, block));

	// A trigger in no layer finds nothing, and nothing finds it.
	second.GetComponent<CircleCollider2DComponent>().CollisionLayers = 0;
	physics->Step();
	CHECK(physics->GetContactEvents().size() == 2);
	CHECK(HasEvent(physics->GetContactEvents(), ContactEventType::TriggerEnd, first, second));
	CHECK(HasEvent(physics->GetContactEvents(), ContactEventType::TriggerEnd, second, first));
}

TEST_CASE("Contacts are reported once for every pair of entities", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity floor = CreateFloor(scene);
	// Both colliders of the box touch the floor.
	const Entity box = CreateBox(scene, "Box", { 0.0f, 1.0f }, { 2.0f, 1.0f });
	box.AddComponent<CircleCollider2DComponent>();

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	const std::vector<ContactEvent2D> landing = CollectEvents(*physics, 60);
	REQUIRE(landing.size() == 1);

	const ContactEvent2D& begin = landing[0];
	CHECK(begin.Type == ContactEventType::CollisionBegin);
	const bool floorFirst = begin.ColliderA == floor;
	CHECK((floorFirst ? begin.ColliderB : begin.ColliderA) == box);
	CHECK((floorFirst ? begin.BodyA : begin.BodyB) == floor);
	CHECK((floorFirst ? begin.BodyB : begin.BodyA) == box);
	// Where they began touching: on top of the floor, under the box. The normal points from
	// A to B.
	CHECK(begin.Point.y == Approx(0.0f).margin(0.05f));
	CHECK(std::abs(begin.Point.x) <= 1.0f);
	CHECK(begin.Normal.x == Approx(0.0f).margin(1e-4f));
	CHECK(begin.Normal.y == Approx(floorFirst ? 1.0f : -1.0f).margin(1e-4f));

	// Lifted off the floor, the box stops touching it, once.
	box.GetComponent<TransformComponent>().Translation.y = 5.0f;
	physics->Step();
	const std::vector<ContactEvent2D>& lifted = physics->GetContactEvents();
	REQUIRE(lifted.size() == 1);
	CHECK(lifted[0].Type == ContactEventType::CollisionEnd);
	CHECK(lifted[0].ColliderA == begin.ColliderA);
	CHECK(lifted[0].ColliderB == begin.ColliderB);
	CHECK(lifted[0].Point == glm::vec2(0.0f));
}

TEST_CASE("Colliders that are made again go on touching", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity floor = CreateFloor(scene);
	const Entity box = CreateBox(scene, "Box", { 0.0f, 0.5f });

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	REQUIRE(CountEvents(CollectEvents(*physics, 60), ContactEventType::CollisionBegin) == 1);

	SECTION("its friction changes")
	{
		box.GetComponent<BoxCollider2DComponent>().Friction = 0.2f;
	}

	SECTION("its size changes")
	{
		box.GetComponent<BoxCollider2DComponent>().Size = { 1.5f, 1.0f };
	}

	SECTION("it is stretched")
	{
		box.GetComponent<TransformComponent>().Scale = { 1.5f, 1.0f };
	}

	SECTION("it is moved along the floor")
	{
		box.GetComponent<TransformComponent>().Translation.x = 2.0f;
	}

	SECTION("the floor changes")
	{
		floor.GetComponent<BoxCollider2DComponent>().Restitution = 0.1f;
	}

	CHECK(CollectEvents(*physics, 10).empty());

	// They still touch: lifted off the floor, the box stops touching it.
	box.GetComponent<TransformComponent>().Translation.y = 5.0f;
	physics->Step();
	CHECK(GetEvents(*physics, ContactEventType::CollisionEnd).size() == 1);
}

TEST_CASE("Entities that are destroyed, deactivated or lose their colliders stop touching", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity floor = CreateFloor(scene);
	const Entity box = CreateBox(scene, "Box", { 0.0f, 0.5f });

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	REQUIRE(CountEvents(CollectEvents(*physics, 10), ContactEventType::CollisionBegin) == 1);

	SECTION("destroyed")
	{
		scene.DestroyEntity(box);
		physics->Step();

		const std::vector<ContactEvent2D>& events = physics->GetContactEvents();
		REQUIRE(events.size() == 1);
		CHECK(events[0].Type == ContactEventType::CollisionEnd);
		const bool floorFirst = events[0].ColliderA == floor;
		CHECK((floorFirst || events[0].ColliderB == floor));
		CHECK_FALSE((floorFirst ? events[0].ColliderB : events[0].ColliderA).IsValid());
		CHECK(physics->GetBodyCount() == 1);
		CHECK(physics->GetColliderCount() == 1);
	}

	SECTION("deactivated")
	{
		box.SetActive(false);
		physics->Step();
		CHECK(GetEvents(*physics, ContactEventType::CollisionEnd).size() == 1);
		CHECK(physics->GetContactEvents().size() == 1);
		CHECK(physics->GetBodyCount() == 1);
		const glm::vec2 left = GetPosition(box);

		// Active again, the box is where it was left.
		box.SetActive(true);
		physics->Step();
		CHECK(physics->GetBodyCount() == 2);
		CHECK(GetEvents(*physics, ContactEventType::CollisionBegin).size() == 1);
		CHECK(GetPosition(box).y == Approx(left.y).margin(0.01f));
	}

	SECTION("its parent is deactivated")
	{
		const Entity parent = scene.CreateEntity("Parent");
		box.SetParent(parent);
		parent.SetActive(false);
		physics->Step();
		CHECK(GetEvents(*physics, ContactEventType::CollisionEnd).size() == 1);
		CHECK(physics->GetBodyCount() == 1);
	}

	SECTION("its collider is removed")
	{
		box.RemoveComponent<BoxCollider2DComponent>();
		physics->Step();
		CHECK(GetEvents(*physics, ContactEventType::CollisionEnd).size() == 1);
		CHECK(physics->GetBodyCount() == 2);
		CHECK(physics->GetColliderCount() == 1);
	}

	SECTION("it becomes a trigger")
	{
		box.GetComponent<BoxCollider2DComponent>().IsTrigger = true;
		physics->Step();
		const std::vector<ContactEvent2D>& events = physics->GetContactEvents();
		CHECK(events.size() == 2);
		CHECK(CountEvents(events, ContactEventType::CollisionEnd) == 1);
		CHECK(HasEvent(events, ContactEventType::TriggerBegin, box, floor));
	}

	SECTION("its body is removed")
	{
		// A static collider does not touch the static floor.
		box.RemoveComponent<Rigidbody2DComponent>();
		physics->Step();
		CHECK(physics->GetContactEvents().size() == 1);
		CHECK(GetEvents(*physics, ContactEventType::CollisionEnd).size() == 1);
		CHECK(physics->GetBodyCount() == 2);
	}
}

TEST_CASE("Bodies wake up for what changes around them", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity ground = CreateStatic(scene, "Ground", { 0.0f, -0.5f }, MakeBox({ 20.0f, 1.0f }));
	const Entity box = CreateBox(scene, "Box", { 0.0f, 0.5f });

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	// Long enough for the box to fall asleep.
	RunSteps(*physics, 120);
	const float resting = GetPosition(box).y;
	float expectedChange = -0.5f;

	SECTION("the ground moves away")
	{
		ground.GetComponent<TransformComponent>().Translation.y = -10.5f;
	}

	SECTION("the ground is destroyed")
	{
		scene.DestroyEntity(ground);
	}

	SECTION("the ground loses its collider")
	{
		ground.RemoveComponent<BoxCollider2DComponent>();
	}

	SECTION("the ground becomes a trigger")
	{
		ground.GetComponent<BoxCollider2DComponent>().IsTrigger = true;
	}

	SECTION("the ground is deactivated")
	{
		ground.SetActive(false);
	}

	SECTION("gravity turns around")
	{
		physics->SetGravity({ 0.0f, c_Gravity });
		expectedChange = 0.5f;
	}

	RunSteps(*physics, 30);
	if (expectedChange < 0.0f)
		CHECK(GetPosition(box).y < resting + expectedChange);
	else
		CHECK(GetPosition(box).y > resting + expectedChange);
}

TEST_CASE("Pushes move dynamic bodies", "[physics][physicsworld2d]")
{
	Scene scene;
	// Two by one, of density one: a mass of 2 and a rotational inertia of 2 * (4 + 1) / 12.
	const Entity box = CreateBox(scene, "Box", { 0.0f, 0.0f }, { 2.0f, 1.0f });
	const float inertia = 2.0f * 5.0f / 12.0f;

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);
	REQUIRE(physics->GetMass(box) == Approx(2.0f));

	SECTION("an impulse changes the velocity at once")
	{
		physics->ApplyImpulse(box, { 4.0f, -2.0f });
		CHECK(GetBody(box).LinearVelocity.x == Approx(2.0f));
		CHECK(GetBody(box).LinearVelocity.y == Approx(-1.0f));
		CHECK(GetBody(box).AngularVelocity == 0.0f);
		physics->Step();
		CHECK(GetPosition(box).x == Approx(2.0f / 60.0f).margin(1e-6f));
		CHECK(GetPosition(box).y == Approx(-1.0f / 60.0f).margin(1e-6f));
	}

	SECTION("a force pushes for one step")
	{
		physics->ApplyForce(box, { 120.0f, 0.0f });
		CHECK(GetBody(box).LinearVelocity == glm::vec2(0.0f));
		physics->Step();
		CHECK(GetBody(box).LinearVelocity.x == Approx(1.0f).margin(1e-5f));
		physics->Step();
		CHECK(GetBody(box).LinearVelocity.x == Approx(1.0f).margin(1e-5f));
	}

	SECTION("a push off the center of mass turns the body")
	{
		physics->ApplyImpulseAtPoint(box, { 0.0f, 1.0f }, { 1.0f, 0.0f });
		CHECK(GetBody(box).LinearVelocity.y == Approx(0.5f));
		CHECK(GetBody(box).AngularVelocity == Approx(1.0f / inertia));

		physics->ApplyAngularImpulse(box, -1.0f);
		CHECK(GetBody(box).AngularVelocity == Approx(0.0f).margin(1e-5f));

		physics->ApplyForceAtPoint(box, { 0.0f, -60.0f }, { -1.0f, 0.0f });
		physics->Step();
		CHECK(GetBody(box).LinearVelocity.y == Approx(0.0f).margin(1e-5f));
		CHECK(GetBody(box).AngularVelocity == Approx(1.0f / inertia).margin(1e-4f));
	}

	SECTION("a torque turns the body for one step")
	{
		physics->ApplyTorque(box, 60.0f * inertia);
		physics->Step();
		CHECK(GetBody(box).AngularVelocity == Approx(1.0f).margin(1e-4f));
		physics->Step();
		CHECK(GetBody(box).AngularVelocity == Approx(1.0f).margin(1e-4f));
	}

	SECTION("pushes act on bodies made in the same frame")
	{
		const Entity late = CreateBox(scene, "Late", { 5.0f, 0.0f });
		physics->ApplyImpulse(late, { 3.0f, 0.0f });
		CHECK(GetBody(late).LinearVelocity.x == Approx(3.0f));
		CHECK(physics->GetBodyCount() == 2);
		physics->Step();
		CHECK(GetPosition(late).x == Approx(5.05f).margin(1e-5f));

		// With the colliders below them.
		const Entity heavy = CreateAt(scene, "Heavy", { 10.0f, 0.0f });
		heavy.AddComponent<Rigidbody2DComponent>();
		const Entity part = CreateAt(scene, "Part", { 0.0f, 0.0f });
		part.SetParent(heavy, false);
		part.AddComponent<BoxCollider2DComponent>().Density = 4.0f;
		CHECK(physics->GetMass(heavy) == Approx(4.0f));
	}
}

TEST_CASE("Pushes leave bodies alone that are not dynamic or not active", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity fixed = CreateBox(scene, "Fixed", { 0.0f, 0.0f }, { 1.0f, 1.0f }, RigidbodyType::Static);
	const Entity carried = CreateBox(scene, "Carried", { 5.0f, 0.0f }, { 1.0f, 1.0f }, RigidbodyType::Kinematic);
	const Entity sleeping = CreateBox(scene, "Asleep", { 10.0f, 0.0f });
	sleeping.SetActive(false);

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);
	for (const Entity entity : { fixed, carried, sleeping })
	{
		physics->ApplyImpulse(entity, { 1.0f, 0.0f });
		physics->ApplyImpulseAtPoint(entity, { 1.0f, 0.0f }, { 0.0f, 1.0f });
		physics->ApplyForce(entity, { 100.0f, 0.0f });
		physics->ApplyForceAtPoint(entity, { 100.0f, 0.0f }, { 0.0f, 1.0f });
		physics->ApplyTorque(entity, 100.0f);
		physics->ApplyAngularImpulse(entity, 100.0f);
		CHECK(physics->GetMass(entity) == 0.0f);
	}
	physics->Step();

	CHECK(GetPosition(fixed) == glm::vec2(0.0f, 0.0f));
	CHECK(GetPosition(carried) == glm::vec2(5.0f, 0.0f));
	CHECK(GetPosition(sleeping) == glm::vec2(10.0f, 0.0f));
	for (const Entity entity : { fixed, carried, sleeping })
	{
		CHECK(GetBody(entity).LinearVelocity == glm::vec2(0.0f));
		CHECK(GetBody(entity).AngularVelocity == 0.0f);
		CHECK(GetRotation(entity) == 0.0f);
	}
}

TEST_CASE("Pushes check what they are given", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity box = CreateBox(scene, "Box", { 0.0f, 0.0f });
	const Entity plain = scene.CreateEntity("Plain");
	const Entity gone = CreateBox(scene, "Gone", { 5.0f, 0.0f });
	scene.DestroyEntity(gone);
	Scene other;
	const Entity stranger = CreateBox(other, "Stranger", { 0.0f, 0.0f });

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);

	for (const Entity entity : { plain, gone, stranger, Entity() })
	{
		CHECK_THROWS_AS(physics->ApplyImpulse(entity, { 1.0f, 0.0f }), AssertionException);
		CHECK_THROWS_AS(physics->ApplyForce(entity, { 1.0f, 0.0f }), AssertionException);
		CHECK_THROWS_AS(physics->ApplyTorque(entity, 1.0f), AssertionException);
		CHECK_THROWS_AS(physics->GetMass(entity), AssertionException);
	}

	CHECK_THROWS_AS(physics->ApplyForce(box, { c_NotANumber, 0.0f }), AssertionException);
	CHECK_THROWS_AS(physics->ApplyImpulse(box, { 0.0f, c_Infinity }), AssertionException);
	CHECK_THROWS_AS(physics->ApplyForceAtPoint(box, { 1.0f, 0.0f }, { 0.0f, c_NotANumber }), AssertionException);
	CHECK_THROWS_AS(physics->ApplyImpulseAtPoint(box, { 1.0f, 0.0f }, { 2.0f * PhysicsWorld2D::QueryLimit, 0.0f }), AssertionException);
	CHECK_THROWS_AS(physics->ApplyTorque(box, c_Infinity), AssertionException);
	CHECK_THROWS_AS(physics->ApplyAngularImpulse(box, c_NotANumber), AssertionException);

	// Nothing was pushed.
	physics->Step();
	CHECK(GetPosition(box) == glm::vec2(0.0f));
	CHECK(GetRotation(box) == 0.0f);
	CHECK(GetPosition(stranger) == glm::vec2(0.0f));
}

TEST_CASE("Pushes change velocities by a limited amount", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity box = CreateBox(scene, "Box", { 0.0f, 0.0f });

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);

	SECTION("nothing goes faster than the speed limit")
	{
		physics->ApplyImpulse(box, { 1.0e30f, 1.0e30f });
		const glm::vec2 velocity = GetBody(box).LinearVelocity;
		CHECK(glm::length(velocity) == Approx(PhysicsWorld2D::MaxSpeed));
		CHECK(velocity.x == Approx(velocity.y));

		physics->Step();
		CHECK(glm::length(GetBody(box).LinearVelocity) == Approx(PhysicsWorld2D::MaxSpeed));
		CHECK(glm::length(GetPosition(box)) == Approx(PhysicsWorld2D::MaxSpeed / 60.0f));
	}

	SECTION("a velocity set in the component is limited as well")
	{
		GetBody(box).LinearVelocity = { -1.0e9f, 0.0f };
		physics->Step();
		CHECK(GetBody(box).LinearVelocity.x == Approx(-PhysicsWorld2D::MaxSpeed));
		CHECK(GetPosition(box).x == Approx(-PhysicsWorld2D::MaxSpeed / 60.0f));
	}

	SECTION("the strongest forces")
	{
		const float strongest = std::numeric_limits<float>::max();
		physics->ApplyForce(box, { strongest, -strongest });
		physics->ApplyTorque(box, strongest);
		physics->Step();
		CHECK(glm::length(GetBody(box).LinearVelocity) == Approx(PhysicsWorld2D::MaxSpeed));
		CHECK(std::isfinite(GetBody(box).AngularVelocity));
		CHECK(std::isfinite(GetRotation(box)));
	}

	SECTION("turning")
	{
		physics->ApplyAngularImpulse(box, 1.0e30f);
		CHECK(GetBody(box).AngularVelocity == Approx(PhysicsWorld2D::VelocityChangeLimit));
		physics->ApplyAngularImpulse(box, -std::numeric_limits<float>::max());
		CHECK(GetBody(box).AngularVelocity == Approx(0.0f).margin(1.0f));

		physics->ApplyImpulseAtPoint(box, { 0.0f, 1.0e30f }, { PhysicsWorld2D::QueryLimit, 0.0f });
		RunSteps(*physics, 10);
		CHECK(std::isfinite(GetBody(box).AngularVelocity));
		CHECK(std::isfinite(GetRotation(box)));
		CHECK(glm::length(GetBody(box).LinearVelocity) <= PhysicsWorld2D::MaxSpeed * 1.0001f);
	}
}

TEST_CASE("The mass of a body comes from its colliders", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity box = CreateBox(scene, "Box", { 0.0f, 0.0f }, { 2.0f, 3.0f });
	box.GetComponent<BoxCollider2DComponent>().Density = 0.5f;
	// Triggers weigh nothing.
	const Entity sensor = CreateAt(scene, "Sensor", { 0.0f, 0.0f });
	sensor.SetParent(box, false);
	sensor.AddComponent<BoxCollider2DComponent>() = MakeTriggerBox({ 10.0f, 10.0f });

	const auto createBody = [&scene](std::string_view name, float x)
	{
		const Entity entity = CreateAt(scene, name, { x, 0.0f });
		entity.AddComponent<Rigidbody2DComponent>();
		return entity;
	};
	const Entity empty = createBody("Empty", 10.0f);
	const Entity weightless = createBody("Weightless", 20.0f);
	weightless.AddComponent<BoxCollider2DComponent>().Density = 0.0f;
	const Entity negative = createBody("Negative", 30.0f);
	negative.AddComponent<BoxCollider2DComponent>().Density = -5.0f;
	const Entity onlyTrigger = createBody("Only Trigger", 40.0f);
	onlyTrigger.AddComponent<CircleCollider2DComponent>().IsTrigger = true;
	const Entity feather = createBody("Feather", 50.0f);
	feather.AddComponent<BoxCollider2DComponent>().Density = 1.0e-12f;
	const Entity dense = createBody("Dense", 60.0f);
	dense.AddComponent<BoxCollider2DComponent>().Density = 1.0e30f;

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);
	CHECK(physics->GetMass(box) == Approx(3.0f));
	// A body whose colliders weigh nothing weighs 1, or it would not fall.
	CHECK(physics->GetMass(empty) == 1.0f);
	CHECK(physics->GetMass(weightless) == 1.0f);
	CHECK(physics->GetMass(negative) == 1.0f);
	CHECK(physics->GetMass(onlyTrigger) == 1.0f);
	// The lightest and the heaviest.
	CHECK(physics->GetMass(feather) == Approx(PhysicsWorld2D::MinimumMass));
	CHECK(physics->GetMass(dense) == Approx(PhysicsWorld2D::MaterialLimit));

	// Light bodies are not flung further than floats reach.
	physics->ApplyImpulse(feather, { 1.0f, 0.0f });
	RunSteps(*physics, 10);
	CHECK(std::isfinite(GetPosition(feather).x));
	CHECK(GetBody(feather).LinearVelocity.x == Approx(PhysicsWorld2D::MaxSpeed));

	// The mass follows the colliders.
	box.GetComponent<BoxCollider2DComponent>().Density = 2.0f;
	CHECK(physics->GetMass(box) == Approx(12.0f));
	box.RemoveComponent<BoxCollider2DComponent>();
	CHECK(physics->GetMass(box) == 1.0f);
}

TEST_CASE("Colliders that are too small, too far or not finite collide with nothing", "[physics][physicsworld2d]")
{
	const float smallest = PhysicsWorld2D::MinimumColliderSize;

	SECTION("boxes")
	{
		CHECK(CountColliders(MakeBox({ 1.0f, 1.0f })) == 1);
		CHECK(CountColliders(MakeBox({ smallest, smallest })) == 1);
		CHECK(CountColliders(MakeBox({ 0.5f * smallest, 1.0f })) == 0);
		CHECK(CountColliders(MakeBox({ 1.0f, 0.0f })) == 0);
		CHECK(CountColliders(MakeBox({ -1.0f, 1.0f })) == 0);
		CHECK(CountColliders(MakeBox({ c_NotANumber, 1.0f })) == 0);
		CHECK(CountColliders(MakeBox({ c_Infinity, 1.0f })) == 0);
		// As far as a box reaches, from its body.
		CHECK(CountColliders(MakeBox({ PhysicsWorld2D::WorldLimit, 1.0f })) == 1);
		CHECK(CountColliders(MakeBox({ 3.0f * PhysicsWorld2D::WorldLimit, 1.0f })) == 0);
		// Scaled down to nothing.
		CHECK(CountColliders(MakeBox({ 1.0f, 1.0f }), { 0.0f, 0.0f }, { 0.0f, 1.0f }) == 0);
	}

	SECTION("circles")
	{
		CircleCollider2DComponent circle;
		CHECK(CountColliders(circle) == 1);
		circle.Radius = 0.5f * smallest;
		CHECK(CountColliders(circle) == 1);
		circle.Radius = 0.4f * smallest;
		CHECK(CountColliders(circle) == 0);
		circle.Radius = -1.0f;
		CHECK(CountColliders(circle) == 0);
		circle.Radius = c_NotANumber;
		CHECK(CountColliders(circle) == 0);
		circle.Radius = 1.0f;
		circle.Offset = { 2.0f * PhysicsWorld2D::WorldLimit, 0.0f };
		CHECK(CountColliders(circle) == 0);
	}

	SECTION("capsules")
	{
		CapsuleCollider2DComponent capsule;
		CHECK(CountColliders(capsule) == 1);
		capsule.Size = { 0.5f * smallest, 1.0f };
		CHECK(CountColliders(capsule) == 0);
		capsule.Size = { 1.0f, c_Infinity };
		CHECK(CountColliders(capsule) == 0);
		capsule.Size = { 1.0f, 0.0f };
		CHECK(CountColliders(capsule) == 0);
	}

	SECTION("members that are not finite")
	{
		BoxCollider2DComponent box;
		box.Offset = { c_NotANumber, 0.0f };
		CHECK(CountColliders(box) == 0);
		box = {};
		box.Density = c_NotANumber;
		CHECK(CountColliders(box) == 0);
		box = {};
		box.Friction = c_Infinity;
		CHECK(CountColliders(box) == 0);
		box = {};
		box.Restitution = -c_Infinity;
		CHECK(CountColliders(box) == 0);
	}

	SECTION("bodies beyond the world limit")
	{
		Scene scene;
		const Entity inside = CreateBox(scene, "Inside", { PhysicsWorld2D::WorldLimit, 0.0f });
		const Entity outside = CreateBox(scene, "Outside", { 0.0f, -2.0f * PhysicsWorld2D::WorldLimit });
		const Entity lost = CreateBox(scene, "Lost", { c_NotANumber, 0.0f });
		const Entity flat = CreateBox(scene, "Flat", { 0.0f, 0.0f });
		flat.GetComponent<TransformComponent>().Scale = { c_Infinity, 1.0f };

		const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
		REQUIRE(physics);
		CHECK(physics->GetBodyCount() == 1);
		CHECK(physics->GetColliderCount() == 1);

		// A body that leaves the world is left out, where it went.
		GetBody(inside).LinearVelocity = { PhysicsWorld2D::MaxSpeed, 0.0f };
		RunSteps(*physics, 2);
		CHECK(physics->GetBodyCount() == 0);
		const glm::vec2 left = GetPosition(inside);
		CHECK(left.x > PhysicsWorld2D::WorldLimit);
		physics->Step();
		CHECK(GetPosition(inside) == left);

		// Back in the world, it is simulated again.
		outside.GetComponent<TransformComponent>().Translation.y = 0.0f;
		lost.GetComponent<TransformComponent>().Translation.x = 10.0f;
		flat.GetComponent<TransformComponent>().Scale = { 1.0f, 1.0f };
		physics->Step();
		CHECK(physics->GetBodyCount() == 3);
	}
}

TEST_CASE("Thin boxes collide with nothing when floats cannot hold their corners well enough", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity holder = CreateAt(scene, "Holder", { 0.0f, 0.0f });
	holder.AddComponent<Rigidbody2DComponent>().Type = RigidbodyType::Static;
	const auto addBox = [&](std::string_view name, float rotation, const glm::vec2& size)
	{
		const Entity entity = CreateAt(scene, name, { 0.0f, 0.0f }, rotation);
		entity.SetParent(holder, false);
		entity.AddComponent<BoxCollider2DComponent>().Size = size;
		return entity;
	};
	const float eighth = 0.25f * glm::pi<float>();
	const Entity straight = addBox("Straight", 0.0f, { 1000.0f, 0.001f });
	const Entity turned = addBox("Turned", eighth, { 1000.0f, 0.001f });
	const Entity thicker = addBox("Thicker", eighth, { 100.0f, 0.01f });

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);

	// A million times as long as wide is too thin for a box turned in its body. A box that is
	// not turned in it keeps its corners exactly, and ten thousand times is fine either way.
	CHECK(physics->GetColliderCount() == 2);
	CHECK(Contains(physics->OverlapPoint({ 400.0f, 0.0f }), straight));
	CHECK(Contains(physics->OverlapPoint({ 30.0f, 30.0f }), thicker));
	CHECK_FALSE(Contains(physics->OverlapPoint({ 300.0f, 300.0f }), turned));
}

TEST_CASE("Capsules hardly longer than they are wide are circles", "[physics][physicsworld2d]")
{
	Scene scene;
	CapsuleCollider2DComponent round;
	round.Size = { 1.0f, 1.0f };
	const Entity ball = CreateStatic(scene, "Ball", { 0.0f, 0.0f }, round);
	const Entity pill = CreateStatic(scene, "Pill", { 5.0f, 0.0f }, CapsuleCollider2DComponent());

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	CHECK(physics->GetColliderCount() == 2);

	// Round: a box would hold the first of these points.
	CHECK(physics->OverlapPoint({ 0.4f, 0.4f }).empty());
	CHECK(Contains(physics->OverlapPoint({ 0.34f, 0.34f }), ball));
	CHECK(Contains(physics->OverlapPoint({ 0.49f, 0.0f }), ball));

	// Half a unit wide and one long: straight sides and round ends.
	CHECK(Contains(physics->OverlapPoint({ 5.0f, 0.49f }), pill));
	CHECK(Contains(physics->OverlapPoint({ 5.24f, 0.2f }), pill));
	CHECK(physics->OverlapPoint({ 5.24f, 0.49f }).empty());
	CHECK(physics->OverlapPoint({ 5.26f, 0.0f }).empty());
}

TEST_CASE("Rays find the first collider in their way", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity closer = CreateStatic(scene, "Closer", { 3.0f, 0.0f }, MakeBox({ 1.0f, 1.0f }));
	BoxCollider2DComponent layered = MakeBox({ 1.0f, 1.0f });
	layered.CollisionLayers = 0b10;
	const Entity further = CreateStatic(scene, "Further", { 6.0f, 0.0f }, layered);
	const Entity zone = CreateStatic(scene, "Zone", { 1.5f, 0.0f }, MakeTriggerBox({ 1.0f, 1.0f }));
	const Entity holder = CreateAt(scene, "Holder", { 0.0f, 5.0f });
	holder.AddComponent<Rigidbody2DComponent>().Type = RigidbodyType::Static;
	const Entity part = CreateAt(scene, "Part", { 3.0f, 0.0f });
	part.SetParent(holder, false);
	part.AddComponent<CircleCollider2DComponent>();
	const Entity pill = CreateStatic(scene, "Pill", { 0.0f, -5.0f }, CapsuleCollider2DComponent());

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);

	SECTION("the first collider")
	{
		const std::optional<RayCastHit2D> hit = physics->RayCast({ 0.0f, 0.0f }, { 10.0f, 0.0f });
		REQUIRE(hit);
		CHECK(hit->Collider == closer);
		CHECK(hit->Body == closer);
		CHECK(hit->Point.x == Approx(2.5f));
		CHECK(hit->Point.y == Approx(0.0f).margin(1e-6f));
		CHECK(hit->Normal.x == Approx(-1.0f));
		CHECK(hit->Normal.y == Approx(0.0f).margin(1e-6f));
		CHECK(hit->Distance == Approx(2.5f));
	}

	SECTION("as far as the ray goes")
	{
		CHECK_FALSE(physics->RayCast({ 0.0f, 0.0f }, { 2.0f, 0.0f }));
		CHECK_FALSE(physics->RayCast({ 0.0f, 0.0f }, { -10.0f, 0.0f }));
		CHECK_FALSE(physics->RayCast({ 0.0f, 0.0f }, { 0.0f, 0.0f }));
	}

	SECTION("in the layers asked for")
	{
		const std::optional<RayCastHit2D> hit = physics->RayCast({ 0.0f, 0.0f }, { 10.0f, 0.0f }, 0b10);
		REQUIRE(hit);
		CHECK(hit->Collider == further);
		CHECK(hit->Distance == Approx(5.5f));
		CHECK_FALSE(physics->RayCast({ 0.0f, 0.0f }, { 10.0f, 0.0f }, 0b100));
	}

	SECTION("triggers when asked for")
	{
		const std::optional<RayCastHit2D> hit = physics->RayCast({ 0.0f, 0.0f }, { 10.0f, 0.0f }, AllCollisionLayers, true);
		REQUIRE(hit);
		CHECK(hit->Collider == zone);
		CHECK(hit->Distance == Approx(1.0f));
	}

	SECTION("not the collider the ray starts in")
	{
		const std::optional<RayCastHit2D> fromBox = physics->RayCast({ 3.0f, 0.0f }, { 10.0f, 0.0f });
		REQUIRE(fromBox);
		CHECK(fromBox->Collider == further);
		CHECK(fromBox->Distance == Approx(2.5f));

		const std::optional<RayCastHit2D> fromTrigger = physics->RayCast({ 1.5f, 0.0f }, { 10.0f, 0.0f }, AllCollisionLayers, true);
		REQUIRE(fromTrigger);
		CHECK(fromTrigger->Collider == closer);
		CHECK(fromTrigger->Distance == Approx(1.0f));

		CHECK_FALSE(physics->RayCast({ 3.0f, 5.0f }, { 10.0f, 0.0f }));
		CHECK_FALSE(physics->RayCast({ 0.0f, -5.0f }, { 10.0f, 0.0f }));

		// From outside, the same colliders are found.
		const std::optional<RayCastHit2D> intoPill = physics->RayCast({ -5.0f, -5.0f }, { 10.0f, 0.0f });
		REQUIRE(intoPill);
		CHECK(intoPill->Collider == pill);
		CHECK(intoPill->Distance == Approx(4.75f));
		CHECK(intoPill->Normal.x == Approx(-1.0f));
	}

	SECTION("colliders below a body")
	{
		const std::optional<RayCastHit2D> hit = physics->RayCast({ 0.0f, 5.0f }, { 10.0f, 0.0f });
		REQUIRE(hit);
		CHECK(hit->Collider == part);
		CHECK(hit->Body == holder);
		CHECK(hit->Point.x == Approx(2.5f));
		CHECK(hit->Point.y == Approx(5.0f));
		CHECK(hit->Normal.x == Approx(-1.0f));
	}

	SECTION("from far away")
	{
		// Box2D measures in floats from where the ray comes near the world, four hundred
		// thousand units from the hit, which is as precise as a few hundredths of a unit.
		const float start = -PhysicsWorld2D::QueryLimit;
		const std::optional<RayCastHit2D> hit = physics->RayCast({ start, 0.0f }, { 2.0f * PhysicsWorld2D::QueryLimit, 0.0f });
		REQUIRE(hit);
		CHECK(hit->Collider == closer);
		CHECK(hit->Point.x == Approx(2.5f).margin(0.1f));
		CHECK(hit->Distance == Approx(2.5f - start).margin(0.1f));
	}

	SECTION("of any length")
	{
		const std::optional<RayCastHit2D> hit = physics->RayCast({ 0.0f, 0.0f }, { std::numeric_limits<float>::max(), 0.0f });
		REQUIRE(hit);
		CHECK(hit->Collider == closer);
		CHECK(hit->Distance == Approx(2.5f).margin(0.1f));
		CHECK_FALSE(physics->RayCast({ 0.0f, PhysicsWorld2D::QueryLimit }, { std::numeric_limits<float>::max(), 0.0f }));
	}

	SECTION("what they are given is checked")
	{
		CHECK_THROWS_AS(physics->RayCast({ c_NotANumber, 0.0f }, { 1.0f, 0.0f }), AssertionException);
		CHECK_THROWS_AS(physics->RayCast({ 0.0f, 0.0f }, { c_Infinity, 0.0f }), AssertionException);
		CHECK_THROWS_AS(physics->RayCast({ 2.0f * PhysicsWorld2D::QueryLimit, 0.0f }, { -1.0f, 0.0f }), AssertionException);
	}
}

TEST_CASE("Overlap queries find the colliders in a region", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity left = CreateStatic(scene, "Left", { -2.0f, 0.0f }, MakeBox({ 1.0f, 1.0f }));
	const Entity right = CreateStatic(scene, "Right", { 2.0f, 0.0f }, CircleCollider2DComponent());
	right.AddComponent<BoxCollider2DComponent>();
	const Entity zone = CreateStatic(scene, "Zone", { 0.0f, 3.0f }, MakeTriggerBox({ 1.0f, 1.0f }));
	BoxCollider2DComponent hiddenBox;
	hiddenBox.CollisionLayers = 0b100;
	hiddenBox.CollisionMask = 0;
	const Entity hidden = CreateStatic(scene, "Hidden", { 0.0f, -3.0f }, hiddenBox);
	BoxCollider2DComponent nowhereBox;
	nowhereBox.CollisionLayers = 0;
	CreateStatic(scene, "Nowhere", { 0.0f, 6.0f }, nowhereBox);

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);

	SECTION("points")
	{
		CHECK(physics->OverlapPoint({ -2.0f, 0.0f }) == std::vector<Entity>{ left });
		CHECK(physics->OverlapPoint({ 0.0f, 0.0f }).empty());
		// Each entity once, however many of its colliders hold the point.
		CHECK(physics->OverlapPoint({ 2.0f, 0.0f }) == std::vector<Entity>{ right });
		// The mask of a collider plays no part, its layers do.
		CHECK(physics->OverlapPoint({ 0.0f, -3.0f }) == std::vector<Entity>{ hidden });
		CHECK(physics->OverlapPoint({ 0.0f, -3.0f }, 0b1).empty());
		CHECK(physics->OverlapPoint({ 0.0f, -3.0f }, 0b110) == std::vector<Entity>{ hidden });
		CHECK(physics->OverlapPoint({ 0.0f, 6.0f }).empty());
		CHECK(physics->OverlapPoint({ 0.0f, 3.0f }).empty());
		CHECK(physics->OverlapPoint({ 0.0f, 3.0f }, AllCollisionLayers, true) == std::vector<Entity>{ zone });
	}

	SECTION("circles")
	{
		const std::vector<Entity> found = physics->OverlapCircle({ 0.0f, 0.0f }, 1.6f);
		CHECK(found.size() == 2);
		CHECK(Contains(found, left));
		CHECK(Contains(found, right));
		CHECK(physics->OverlapCircle({ 0.0f, 0.0f }, 1.4f).empty());
		CHECK(physics->OverlapCircle({ -2.0f, 0.0f }, 0.0f) == std::vector<Entity>{ left });
	}

	SECTION("boxes")
	{
		const std::vector<Entity> across = physics->OverlapBox({ 0.0f, 0.0f }, { 3.2f, 0.2f });
		CHECK(across.size() == 2);
		CHECK(Contains(across, left));
		CHECK(Contains(across, right));
		CHECK(physics->OverlapBox({ 0.0f, 0.0f }, { 2.8f, 0.2f }).empty());

		// Turned upright, the box reaches up and down instead.
		const float upright = 0.5f * glm::pi<float>();
		CHECK(physics->OverlapBox({ 0.0f, 0.0f }, { 7.0f, 0.2f }, upright) == std::vector<Entity>{ hidden });
		const std::vector<Entity> withTriggers = physics->OverlapBox({ 0.0f, 0.0f }, { 7.0f, 0.2f }, upright, AllCollisionLayers, true);
		CHECK(withTriggers.size() == 2);
		CHECK(Contains(withTriggers, hidden));
		CHECK(Contains(withTriggers, zone));
		CHECK(physics->OverlapBox({ 0.0f, 0.0f }, { 7.0f, 0.2f }, upright, 0b1).empty());
	}

	SECTION("what they are given is checked")
	{
		const float limit = PhysicsWorld2D::QueryLimit;
		CHECK(physics->OverlapPoint({ limit, -limit }).empty());
		CHECK_THROWS_AS(physics->OverlapPoint({ 2.0f * limit, 0.0f }), AssertionException);
		CHECK_THROWS_AS(physics->OverlapPoint({ 0.0f, c_NotANumber }), AssertionException);
		CHECK_THROWS_AS(physics->OverlapCircle({ 0.0f, 0.0f }, -1.0f), AssertionException);
		CHECK_THROWS_AS(physics->OverlapCircle({ 0.0f, 0.0f }, c_NotANumber), AssertionException);
		CHECK_THROWS_AS(physics->OverlapCircle({ 0.0f, 0.0f }, 2.0f * limit), AssertionException);
		CHECK_THROWS_AS(physics->OverlapBox({ 0.0f, 0.0f }, { -1.0f, 1.0f }), AssertionException);
		CHECK_THROWS_AS(physics->OverlapBox({ 0.0f, 0.0f }, { 1.0f, c_Infinity }), AssertionException);
		CHECK_THROWS_AS(physics->OverlapBox({ 0.0f, 0.0f }, { 1.0f, 1.0f }, c_NotANumber), AssertionException);
	}
}

TEST_CASE("Queries see the world as it was after the last step", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity box = CreateStatic(scene, "Box", { 0.0f, 0.0f }, MakeBox({ 1.0f, 1.0f }));

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
	REQUIRE(physics);
	REQUIRE(physics->OverlapPoint({ 0.0f, 0.0f }) == std::vector<Entity>{ box });

	SECTION("a moved collider is found where it was")
	{
		box.GetComponent<TransformComponent>().Translation.x = 5.0f;
		CHECK(physics->OverlapPoint({ 0.0f, 0.0f }) == std::vector<Entity>{ box });
		physics->Step();
		CHECK(physics->OverlapPoint({ 0.0f, 0.0f }).empty());
		CHECK(physics->OverlapPoint({ 5.0f, 0.0f }) == std::vector<Entity>{ box });
	}

	// Except for colliders that would name entities that are gone, or no longer have them.
	SECTION("a destroyed entity is not found")
	{
		scene.DestroyEntity(box);
		CHECK(physics->OverlapPoint({ 0.0f, 0.0f }).empty());
		CHECK_FALSE(physics->RayCast({ -5.0f, 0.0f }, { 10.0f, 0.0f }));
	}

	SECTION("a deactivated entity is not found")
	{
		box.SetActive(false);
		CHECK(physics->OverlapCircle({ 0.0f, 0.0f }, 1.0f).empty());
	}

	SECTION("a removed collider is not found")
	{
		box.RemoveComponent<BoxCollider2DComponent>();
		CHECK(physics->OverlapBox({ 0.0f, 0.0f }, { 1.0f, 1.0f }).empty());
	}
}

TEST_CASE("Values that are not finite are not used", "[physics][physicsworld2d]")
{
	Scene scene;
	const Entity box = CreateBox(scene, "Box", { 0.0f, 0.0f });

	const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
	REQUIRE(physics);

	SECTION("in the component")
	{
		Rigidbody2DComponent& body = GetBody(box);
		body.LinearVelocity = { c_NotANumber, 1.0f };
		body.AngularVelocity = c_Infinity;
		body.GravityScale = c_NotANumber;
		body.LinearDamping = c_NotANumber;
		body.AngularDamping = -c_Infinity;
		RunSteps(*physics, 10);

		// The body went on as it was, and the component has its velocity again.
		CHECK(GetPosition(box) == glm::vec2(0.0f));
		CHECK(GetRotation(box) == 0.0f);
		CHECK(GetBody(box).LinearVelocity == glm::vec2(0.0f));
		CHECK(GetBody(box).AngularVelocity == 0.0f);
	}

	SECTION("in the transform")
	{
		box.GetComponent<TransformComponent>().Rotation = c_NotANumber;
		physics->Step();
		CHECK(physics->GetBodyCount() == 0);
		CHECK(std::isnan(GetRotation(box)));

		box.GetComponent<TransformComponent>().Rotation = 1.0f;
		physics->Step();
		CHECK(physics->GetBodyCount() == 1);
		CHECK(GetRotation(box) == 1.0f);
	}
}

TEST_CASE("Deep hierarchies are taken on without running out of stack", "[physics][physicsworld2d]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	// On a stack this small, nothing that calls itself once for every level of the
	// hierarchy gets to the bottom of it.
	RunWithSmallStack([]()
	{
		Scene scene;
		const Entity top = CreateBox(scene, "Top", { 0.0f, 0.0f });
		Entity bottom = top;
		Entity middle;
		for (size_t level = 1; level < SmallStackDepth; level++)
		{
			const Entity link = scene.CreateEntity("Link");
			link.SetParent(bottom, false);
			bottom = link;
			if (level == SmallStackDepth / 2)
				middle = link;
		}
		// Away from the box at the top, which the circle would push away otherwise.
		middle.GetComponent<TransformComponent>().Translation.x = 5.0f;
		bottom.AddComponent<CircleCollider2DComponent>().Density = 2.0f;
		middle.AddComponent<Rigidbody2DComponent>();

		const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene, GetWeightlessSettings());
		REQUIRE(physics);
		CHECK(physics->GetBodyCount() == 2);
		CHECK(physics->GetColliderCount() == 2);

		// The circle at the bottom is part of the body in the middle.
		CHECK(physics->GetMass(top) == Approx(1.0f));
		CHECK(physics->GetMass(middle) == Approx(0.5f * glm::pi<float>()));
		CHECK(physics->OverlapPoint({ 0.0f, 0.0f }) == std::vector<Entity>{ top });
		CHECK(physics->OverlapPoint({ 5.0f, 0.0f }) == std::vector<Entity>{ bottom });

		// Each body moves on its own.
		physics->ApplyImpulse(top, { 1.0f, 0.0f });
		physics->ApplyImpulse(middle, { 0.0f, 1.0f });
		physics->Step();
		CHECK(GetPosition(top).x == Approx(1.0f / 60.0f).margin(1e-6f));
		CHECK(GetWorldPosition(middle).x == Approx(5.0f).margin(1e-5f));
		CHECK(GetWorldPosition(middle).y == Approx(2.0f / glm::pi<float>() / 60.0f).margin(1e-5f));
		CHECK(GetWorldPosition(bottom) == GetWorldPosition(middle));
	});

	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("At most MaxWorlds physics worlds exist at once", "[physics][physicsworld2d]")
{
	Scene scene;
	std::vector<Scope<PhysicsWorld2D>> worlds;
	for (uint32_t index = 0; index < PhysicsWorld2D::MaxWorlds; index++)
	{
		worlds.push_back(PhysicsWorld2D::Create(scene));
		REQUIRE(worlds.back());
	}

	{
		const ScopedErrorCounter errors;
		CHECK_FALSE(PhysicsWorld2D::Create(scene));
		CHECK(errors.GetErrorCount() == 1);
	}

	// One that goes makes room for another.
	worlds.pop_back();
	CHECK(PhysicsWorld2D::Create(scene));
}

TEST_CASE("Messages of Box2D are logged as warnings", "[physics][physicsworld2d]")
{
	Scene scene;
	const ScopedWarningCounter warnings;
	{
		const ScopedDenormalFlush flush;
		if (!flush.IsSupported())
			SKIP("The processor cannot be made to flush tiny floats to zero, which Box2D warns about");

		const Scope<PhysicsWorld2D> physics = PhysicsWorld2D::Create(scene);
		REQUIRE(physics);
	}

	CHECK(warnings.GetWarningCount() == 1);
	CHECK_THAT(warnings.GetLastWarning(), ContainsSubstring("Box2D: Denormal flushing is enabled"));
}
