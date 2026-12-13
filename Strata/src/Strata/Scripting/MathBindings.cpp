#include "stpch.h"
#include "Strata/Scripting/ScriptGlue.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>

namespace Strata {

	namespace {

		template<glm::length_t L>
		using Vector = glm::vec<L, float>;

		constexpr const char* c_PartNames[] = { "x", "y", "z", "w" };
		constexpr const char* c_WithNames[] = { "with_x", "with_y", "with_z", "with_w" };

		template<glm::length_t L>
		constexpr const char* c_VectorName = L == 2 ? "Vec2" : L == 3 ? "Vec3" : "Vec4";

		[[noreturn]] void ThrowZeroDivision(const char* message)
		{
			py::set_error(PyExc_ZeroDivisionError, message);
			throw py::error_already_set();
		}

		template<glm::length_t L>
		Vector<L> FromSequence(const py::sequence& values)
		{
			// Text is a sequence as well, of characters.
			if (py::isinstance<py::str>(values) || py::isinstance<py::bytes>(values))
				throw py::type_error(fmt::format("a {0} is made of numbers, not of text", c_VectorName<L>));

			const size_t count = py::len(values);
			if (count != (size_t)L)
				throw py::value_error(fmt::format("a {0} is made of {1} numbers, not of {2}", c_VectorName<L>, L, count));

			Vector<L> result(0.0f);
			for (glm::length_t i = 0; i < L; i++)
			{
				const py::object value = values[(size_t)i];
				try
				{
					result[i] = value.cast<float>();
				}
				catch (const py::cast_error&)
				{
					throw py::type_error(fmt::format("a {0} is made of numbers, not of {1}", c_VectorName<L>, py::repr(value).cast<std::string>()));
				}
			}

			return result;
		}

		// The vector of length 1 in the direction of @p vector, or zero when it has none. Scaling
		// first keeps vectors whose length a float cannot hold from turning into zero.
		template<glm::length_t L>
		Vector<L> Normalize(const Vector<L>& vector)
		{
			float largest = 0.0f;
			for (glm::length_t i = 0; i < L; i++)
			{
				// Checked part by part: std::max passes over NaN.
				if (!std::isfinite(vector[i]))
					return Vector<L>(0.0f);

				largest = std::max(largest, std::abs(vector[i]));
			}

			if (largest == 0.0f)
				return Vector<L>(0.0f);

			const Vector<L> scaled = vector / largest;
			return scaled / glm::length(scaled);
		}

		template<glm::length_t L>
		std::string ToRepresentation(const Vector<L>& vector)
		{
			std::string text = c_VectorName<L>;
			text += '(';
			for (glm::length_t i = 0; i < L; i++)
			{
				if (i > 0)
					text += ", ";

				// The shortest number that reads back as the same float.
				text += fmt::format("{}", vector[i]);
			}

			text += ')';
			return text;
		}

		template<glm::length_t L>
		py::class_<Vector<L>> BindVector(py::module_& module, const char* documentation)
		{
			using V = Vector<L>;
			py::class_<V> type(module, c_VectorName<L>, documentation, py::is_final());

			if constexpr (L == 2)
				type.def(py::init([](float x, float y) { return V(x, y); }), py::arg("x") = 0.0f, py::arg("y") = 0.0f);
			else if constexpr (L == 3)
				type.def(py::init([](float x, float y, float z) { return V(x, y, z); }), py::arg("x") = 0.0f, py::arg("y") = 0.0f, py::arg("z") = 0.0f);
			else
				type.def(py::init([](float x, float y, float z, float w) { return V(x, y, z, w); }), py::arg("x") = 0.0f, py::arg("y") = 0.0f, py::arg("z") = 0.0f, py::arg("w") = 0.0f);

			type.def(py::init([](const V& other) { return other; }), py::arg("other"));
			type.def(py::init([](const py::sequence& values) { return FromSequence<L>(values); }), py::arg("values"),
				"Makes a vector of a sequence of as many numbers as it has parts.");

			for (glm::length_t i = 0; i < L; i++)
			{
				const char* part = c_PartNames[i];
				type.def_property(part, [i](const V& vector) { return vector[i]; }, [part](const V&, const py::handle&)
				{
					throw py::attribute_error(fmt::format("{0}.{1} cannot be set: vectors do not change. Make a new one, as with_{1}(value) does",
						c_VectorName<L>, part));
				});

				type.def(c_WithNames[i], [i](const V& vector, float value)
				{
					V result = vector;
					result[i] = value;
					return result;
				}, py::arg("value"), "A copy of the vector with another value of this part.");
			}

			type.def("__repr__", &ToRepresentation<L>);
			type.def("__eq__", [](const V& vector, const py::object& other) -> py::object
			{
				if (!py::isinstance<V>(other))
					return py::reinterpret_borrow<py::object>(Py_NotImplemented);

				return py::bool_(vector == other.cast<const V&>());
			}, py::is_operator());
			type.def("__hash__", [](const V& vector)
			{
				py::tuple parts(L);
				for (glm::length_t i = 0; i < L; i++)
					parts[(size_t)i] = py::float_(vector[i]);

				return py::hash(parts);
			});
			type.def("__len__", [](const V&) { return (size_t)L; });
			type.def("__getitem__", [](const V& vector, py::ssize_t index)
			{
				// Negative indices count from the end, as for tuples.
				const py::ssize_t part = index < 0 ? index + L : index;
				if (part < 0 || part >= L)
					throw py::index_error(fmt::format("{0} has no part {1}", c_VectorName<L>, index));

				return vector[(glm::length_t)part];
			}, py::arg("index"));
			type.def("__iter__", [](const V& vector)
			{
				py::tuple parts(L);
				for (glm::length_t i = 0; i < L; i++)
					parts[(size_t)i] = py::float_(vector[i]);

				return py::iter(parts);
			});
			type.def("__copy__", [](const py::object& self) { return self; });
			type.def("__deepcopy__", [](const py::object& self, const py::handle&) { return self; }, py::arg("memo"));
			type.def("__reduce__", [](const py::object& self)
			{
				return py::make_tuple(py::type::of(self), py::tuple(py::iter(self)));
			});

			type.def("__add__", [](const V& a, const V& b) { return a + b; }, py::is_operator());
			type.def("__sub__", [](const V& a, const V& b) { return a - b; }, py::is_operator());
			type.def("__mul__", [](const V& a, float factor) { return a * factor; }, py::is_operator());
			type.def("__mul__", [](const V& a, const V& b) { return a * b; }, py::is_operator());
			type.def("__rmul__", [](const V& a, float factor) { return factor * a; }, py::is_operator());
			type.def("__truediv__", [](const V& a, float divisor)
			{
				if (divisor == 0.0f)
					ThrowZeroDivision("division of a vector by zero");

				return a / divisor;
			}, py::is_operator());
			type.def("__truediv__", [](const V& a, const V& b)
			{
				for (glm::length_t i = 0; i < L; i++)
				{
					if (b[i] == 0.0f)
						ThrowZeroDivision("division of a vector by one with a part of zero");
				}

				return a / b;
			}, py::is_operator());
			type.def("__neg__", [](const V& a) { return -a; });

			type.def("length", [](const V& vector) { return glm::length(vector); }, "The length of the vector.");
			type.def("length_squared", [](const V& vector) { return glm::dot(vector, vector); },
				"The square of the length, which takes less work: for comparing lengths.");
			type.def("normalized", &Normalize<L>, "The vector of length 1 in the same direction, or zero when there is none: for zero, and for vectors with a part that is not finite.");
			type.def("dot", [](const V& a, const V& b) { return glm::dot(a, b); }, py::arg("other"), "The dot product.");
			type.def("distance", [](const V& a, const V& b) { return glm::length(b - a); }, py::arg("other"),
				"The distance between the points that the vectors lead to.");
			type.def("lerp", [](const V& a, const V& b, float t) { return a + (b - a) * t; }, py::arg("other"), py::arg("t"),
				"The vector a fraction t of the way to another one: itself for 0, the other for 1.");

			type.attr("ZERO") = V(0.0f);
			type.attr("ONE") = V(1.0f);

			py::implicitly_convertible<py::tuple, V>();
			py::implicitly_convertible<py::list, V>();
			return type;
		}

	}

	void BindMath(py::module_& module)
	{
		auto vec2 = BindVector<2>(module, "A 2D vector of floats, which does not change. Tuples and lists of 2 numbers do where one is expected.");
		vec2.def("angle", [](const glm::vec2& vector) { return std::atan2(vector.y, vector.x); },
			"The angle from the x axis to the vector, in radians, counterclockwise: from -pi to pi.");
		vec2.def("rotated", [](const glm::vec2& vector, float angle)
		{
			const float cosine = std::cos(angle);
			const float sine = std::sin(angle);
			return glm::vec2(cosine * vector.x - sine * vector.y, sine * vector.x + cosine * vector.y);
		}, py::arg("angle"), "The vector turned by an angle in radians, counterclockwise.");
		vec2.attr("UP") = glm::vec2(0.0f, 1.0f);
		vec2.attr("DOWN") = glm::vec2(0.0f, -1.0f);
		vec2.attr("LEFT") = glm::vec2(-1.0f, 0.0f);
		vec2.attr("RIGHT") = glm::vec2(1.0f, 0.0f);

		auto vec3 = BindVector<3>(module, "A 3D vector of floats, which does not change. Tuples and lists of 3 numbers do where one is expected.");
		vec3.def("cross", [](const glm::vec3& a, const glm::vec3& b) { return glm::cross(a, b); }, py::arg("other"), "The cross product.");
		vec3.def_property_readonly("xy", [](const glm::vec3& vector) { return glm::vec2(vector); }, "The x and y parts.");

		auto vec4 = BindVector<4>(module, "A 4D vector of floats, which does not change; colors are Vec4s of red, green, blue and alpha. Tuples and lists of 4 numbers do where one is expected.");
		vec4.def_property_readonly("xyz", [](const glm::vec4& vector) { return glm::vec3(vector); }, "The x, y and z parts.");
	}

	void RequireFinite(float value, const char* name)
	{
		if (!std::isfinite(value))
			throw py::value_error(fmt::format("{0} has to be a finite number, not {1}", name, value));
	}

	void RequireFinite(const glm::vec2& value, const char* name)
	{
		if (!std::isfinite(value.x) || !std::isfinite(value.y))
			throw py::value_error(fmt::format("{0} has to be made of finite numbers, not {1}", name, ToRepresentation<2>(value)));
	}

	void RequireFinite(const glm::vec3& value, const char* name)
	{
		if (!std::isfinite(value.x) || !std::isfinite(value.y) || !std::isfinite(value.z))
			throw py::value_error(fmt::format("{0} has to be made of finite numbers, not {1}", name, ToRepresentation<3>(value)));
	}

	void RequireFinite(const glm::vec4& value, const char* name)
	{
		if (!std::isfinite(value.x) || !std::isfinite(value.y) || !std::isfinite(value.z) || !std::isfinite(value.w))
			throw py::value_error(fmt::format("{0} has to be made of finite numbers, not {1}", name, ToRepresentation<4>(value)));
	}

}
