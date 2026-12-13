#pragma once

#include <cstdint>

namespace Strata {

	class EditorAutomation;

	/// The tools that show the scene as an image and make images for games: render_scene,
	/// create_image and set_texture_settings.
	class ImageTools
	{
	public:
		/// How many pixels wide and high the images of render_scene and create_image are at
		/// most.
		static constexpr uint32_t MaxImageSize = 2048;

		/// Offers the tools through @p automation.
		static void Add(EditorAutomation& automation);
	};

}
