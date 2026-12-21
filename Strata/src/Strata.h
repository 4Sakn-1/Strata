#pragma once

// For use by Strata applications

#include "Strata/Core/Base.h"

#include "Strata/Core/Application.h"
#include "Strata/Core/Layer.h"
#include "Strata/Core/Log.h"
#include "Strata/Core/LogFile.h"
#include "Strata/Core/Assert.h"

#include "Strata/Core/Timestep.h"
#include "Strata/Core/Timer.h"
#include "Strata/Core/UUID.h"
#include "Strata/Core/Buffer.h"
#include "Strata/Core/FileSystem.h"
#include "Strata/Core/CommandLine.h"

#include "Strata/Core/Input.h"
#include "Strata/Core/KeyCodes.h"
#include "Strata/Core/MouseCodes.h"
#include "Strata/Core/GamepadCodes.h"

#include "Strata/Events/Event.h"
#include "Strata/Events/ApplicationEvent.h"
#include "Strata/Events/KeyEvent.h"
#include "Strata/Events/MouseEvent.h"

#include "Strata/Utils/PlatformUtils.h"

#include "Strata/Debug/CrashHandler.h"

// ---Renderer------------------------
#include "Strata/Renderer/GraphicsContext.h"
#include "Strata/Renderer/Renderer.h"
#include "Strata/Renderer/Renderer2D.h"

#include "Strata/Renderer/Image.h"
#include "Strata/Renderer/Texture.h"
#include "Strata/Renderer/PixelTexture.h"
#include "Strata/Renderer/Framebuffer.h"
#include "Strata/Renderer/Font.h"
#include "Strata/Renderer/Camera.h"
// -----------------------------------

// ---Assets--------------------------
#include "Strata/Asset/AssetPath.h"
#include "Strata/Asset/AssetSource.h"
#include "Strata/Asset/AssetPack.h"
#include "Strata/Asset/AssetManager.h"
#include "Strata/Asset/AssetRef.h"
#include "Strata/Asset/TextureImporter.h"

#include "Strata/Project/Project.h"
// -----------------------------------

// ---Scene---------------------------
#include "Strata/Math/Math.h"

#include "Strata/Scene/Components.h"
#include "Strata/Scene/Scene.h"
#include "Strata/Scene/Entity.h"
#include "Strata/Scene/SceneCamera.h"
#include "Strata/Scene/SceneSerializer.h"
#include "Strata/Scene/Prefab.h"
#include "Strata/Scene/SceneRenderer.h"
// -----------------------------------

// ---Physics-------------------------
#include "Strata/Physics/PhysicsSettings.h"
#include "Strata/Physics/PhysicsWorld2D.h"
// -----------------------------------

// ---Simulation----------------------
#include "Strata/Simulation/MaterialTable.h"
#include "Strata/Simulation/MaterialWorld.h"
#include "Strata/Simulation/MaterialWorldPainter.h"
// -----------------------------------

// ---Audio---------------------------
#include "Strata/Audio/AudioEngine.h"
#include "Strata/Audio/AudioClip.h"
#include "Strata/Audio/Sound.h"
#include "Strata/Audio/SceneAudio.h"
// -----------------------------------

// ---Games---------------------------
#include "Strata/Game/Game.h"
#include "Strata/Game/GameLayer.h"
#include "Strata/Game/GameCommandLine.h"
#include "Strata/Game/GameExporter.h"
// -----------------------------------
