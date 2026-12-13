#pragma once

#include <glm/glm.hpp>

#include <cstdint>

namespace Strata {

	/// How the physics of a game behaves; part of its project settings. See PhysicsWorld2D.
	struct PhysicsSettings
	{
		/// The largest values the counts below may have. The smallest is 1.
		static constexpr uint32_t StepsPerSecondLimit = 1000;
		static constexpr uint32_t SubStepsLimit = 32;
		static constexpr uint32_t StepsPerFrameLimit = 100;

		/// How everything that falls speeds up, in units per second squared. The physics
		/// works best with one unit standing for one meter.
		glm::vec2 Gravity = { 0.0f, -9.81f };
		/// How often per second of game time the world is simulated, whatever the frame rate.
		uint32_t StepsPerSecond = 60;
		/// How many parts every step is solved in. More make stacks of bodies steadier, and
		/// take more time.
		uint32_t SubSteps = 4;
		/// The most steps one frame may take. When frames take longer than that, the game
		/// slows down rather than falling ever further behind.
		uint32_t MaxStepsPerFrame = 8;
	};

}
