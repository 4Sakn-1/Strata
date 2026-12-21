#pragma once

// The glue between Python and the engine, for the files of Strata/Scripting alone: it brings
// in pybind11 and Python, which the rest of the engine does not see.

#include "Strata/Scene/Entity.h"
#include "Strata/Scripting/ScriptEngine.h"

#include <pybind11/pybind11.h>
// The same conversions of standard types in every file that uses Python.
#include <pybind11/stl.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// pybind11 gives its types hidden visibility with GCC and Clang, and a type that holds one of
// them must not be more visible than it: the types of the glue that hold Python objects are
// hidden as well.
#if defined(__GNUG__) && !defined(_WIN32)
	#define ST_CORE_PYTHON_VISIBILITY __attribute__((visibility("hidden")))
#else
	#define ST_CORE_PYTHON_VISIBILITY
#endif

namespace Strata {

	namespace py = pybind11;

	class ScriptRun;

	/// An entity as scripts hold it: strata.Entity. Scripts can hold on to it after the entity
	/// was destroyed and after the run of its scene ended, so every use checks that both are
	/// still there (see ResolveEntity).
	struct ScriptEntity
	{
		Entity Handle;
		/// The run of the scene of the entity (see BeginScriptRun).
		uint64_t RunID = 0;

		bool operator==(const ScriptEntity& other) const { return Handle == other.Handle && RunID == other.RunID; }
	};

	/// A running scene as scripts hold it: strata.Scene.
	struct ScriptScene
	{
		uint64_t RunID = 0;
	};

	/// What a script hears of a contact of its entity: strata.Contact. The entities are those
	/// of the other side, or None for one that no longer exists.
	struct ST_CORE_PYTHON_VISIBILITY ScriptContact
	{
		/// The entity of the other collider, and that of its body.
		py::object Collider;
		py::object Body;
		/// Where a collision began, and the direction from the entity of the script to the
		/// other one there. Zero for the other contacts.
		glm::vec2 Point = { 0.0f, 0.0f };
		glm::vec2 Normal = { 0.0f, 0.0f };
	};

	/// Where a ray of strata.Scene.raycast hit: strata.RaycastHit.
	struct ST_CORE_PYTHON_VISIBILITY ScriptRaycastHit
	{
		/// The entity of the collider that was hit, and that of its body.
		py::object Collider;
		py::object Body;
		glm::vec2 Point = { 0.0f, 0.0f };
		glm::vec2 Normal = { 0.0f, 0.0f };
		float Distance = 0.0f;
	};

	/// A script class, as LoadScriptClass found it.
	struct ST_CORE_PYTHON_VISIBILITY ScriptClass
	{
		py::object Class;
		std::vector<ScriptField> Fields;
	};

	/// Registers the scripts of a scene that starts running, and returns the number of the
	/// run: never 0 and never used again. When no other run is going, the modules of the game
	/// are imported anew from now on.
	uint64_t BeginScriptRun(ScriptRun& run);
	/// Ends the run that BeginScriptRun numbered @p runID.
	void EndScriptRun(uint64_t runID);
	/// The runs that are going, in the order they began.
	std::vector<ScriptRun*> GetScriptRuns();

	/// The run with the number @p runID, or null for one that ended. Throws as
	/// RequireScriptThread does.
	ScriptRun* FindScriptRun(uint64_t runID);

	/// Whether the caller is on the thread of the script engine, which runs.
	bool IsScriptThread();
	/// Throws std::runtime_error, which scripts see as a RuntimeError, when the caller is not
	/// on the thread of the script engine.
	void RequireScriptThread();
	/// The run with the number @p runID. Throws as RequireScriptThread does, and when the run
	/// ended.
	ScriptRun& ResolveRun(uint64_t runID);
	/// The entity a script holds. Throws as ResolveRun does, and when the entity was
	/// destroyed.
	Entity ResolveEntity(const ScriptEntity& entity);

	/// Imports the class @p className of the script file @p file and finds its fields.
	/// Returns no value and logs an error when the file cannot be imported, has no such class
	/// or one that is not derived from strata.Script, or its fields cannot be read.
	std::optional<ScriptClass> LoadScriptClass(std::string_view file, std::string_view className);

	/// The fields of a script class (see ScriptField). Returns no value and logs an error
	/// when they cannot be read. @p file and @p className name the class in messages.
	std::optional<std::vector<ScriptField>> ReadScriptFields(const py::handle& scriptClass, std::string_view file, std::string_view className);

	/// The file and the name that a ScriptComponent names a script class by. Throws a
	/// TypeError for what is not a class derived from strata.Script, and a ValueError for a
	/// class that is not defined at the top of a script file of the game.
	std::pair<std::string, std::string> GetScriptName(const py::handle& scriptClass);

	/// The module strata of the running script engine.
	py::module_& GetScriptModule();

	/// An asset path that a script gives, normalized (see AssetPath::Normalize). Throws a
	/// ValueError for one that is not an asset path.
	std::string ToAssetPath(const std::string& path);

	/// The exception @p error with its traceback, as Python prints it.
	std::string FormatPythonError(const py::error_already_set& error);

	/// Throw a ValueError, which @p name names, for values that are not finite.
	void RequireFinite(float value, const char* name);
	/// The same for a vector, any of whose parts is not finite.
	void RequireFinite(const glm::vec2& value, const char* name);
	/// The same for a vector, any of whose parts is not finite.
	void RequireFinite(const glm::vec3& value, const char* name);
	/// The same for a vector, any of whose parts is not finite.
	void RequireFinite(const glm::vec4& value, const char* name);
	/// Throws a ValueError, which @p name names, for a point that the physics cannot reach:
	/// one that is not finite or further than PhysicsWorld2D::QueryLimit from the origin.
	void RequireWithinReach(const glm::vec2& point, const char* name);

	/// The bytes that an object with the buffer protocol lends, such as bytes, a bytearray, a
	/// memoryview or an array, for as long as this lives.
	class BorrowedBuffer
	{
	public:
		/// Borrows the bytes of @p object as they lie in memory. Throws a TypeError, which
		/// @p name names, for an object without the buffer protocol, and a ValueError for one
		/// whose bytes do not lie in memory in one piece. When the object refuses to lend its
		/// bytes for another reason, such as a memoryview that was released, the error that it
		/// raised is thrown as a py::error_already_set.
		BorrowedBuffer(const py::handle& object, const char* name);
		~BorrowedBuffer();

		BorrowedBuffer(const BorrowedBuffer&) = delete;
		BorrowedBuffer& operator=(const BorrowedBuffer&) = delete;

		std::span<const uint8_t> GetBytes() const { return { static_cast<const uint8_t*>(m_View.buf), (size_t)m_View.len }; }
	private:
		Py_buffer m_View{};
	};

	/// The components of entities, as the classes of the module (strata.Transform,
	/// strata.SpriteRenderer and the others) stand for them. Each throws a TypeError for a
	/// class that is not one of them, and the others as the methods of strata.Entity say.
	void RequireComponentType(const py::handle& type);
	/// Whether @p entity, which the caller has resolved already (see ResolveEntity), has the
	/// component that @p type stands for.
	bool HasComponent(Entity entity, const py::handle& type);
	/// The component of the entity that @p type stands for, as an object of that class, or
	/// None when the entity has none.
	py::object GetComponent(const ScriptEntity& entity, const py::handle& type);
	/// Adds the component that @p type stands for, with its defaults, and returns it.
	/// Throws a ValueError for strata.Transform and for a component the entity has already.
	py::object AddComponent(const ScriptEntity& entity, const py::handle& type);
	/// Removes the component that @p type stands for. Throws a ValueError for
	/// strata.Transform and for a component the entity does not have.
	void RemoveComponent(const ScriptEntity& entity, const py::handle& type);
	/// The transform of an entity, which every entity has.
	py::object GetTransform(const ScriptEntity& entity);

	/// Makes the module strata: the classes and functions of the engine, then the part that
	/// is written in Python (Resources/Scripting/strata.py), which uses them.
	void BindModule(py::module_& module);

	// The parts of the module strata, in the order BindModule makes them.
	/// The vectors strata.Vec2, strata.Vec3 and strata.Vec4.
	void BindMath(py::module_& module);
	/// strata.Entity, strata.Scene, strata.Contact and strata.RaycastHit.
	void BindScene(py::module_& module);
	/// strata.PixelTexture.
	void BindTextures(py::module_& module);
	/// strata.MaterialWorld, with strata.Material, strata.MaterialKind and
	/// strata.MaterialRaycastHit.
	void BindSimulation(py::module_& module);
	/// The classes of the components and the enumerations they use, such as
	/// strata.RigidbodyType.
	void BindComponents(py::module_& module);
	/// The names of keys, mouse buttons and the buttons and axes of gamepads (strata.Key and
	/// the others), and strata.Input.
	void BindInput(py::module_& module);

}
