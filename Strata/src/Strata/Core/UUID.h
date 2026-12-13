#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace Strata {

	/// 64-bit universally unique identifier used for entities and assets.
	///
	/// A default constructed UUID is a fresh random value. The value 0 is reserved as the
	/// "null" identifier (see UUID::Null) and is never produced by the generator.
	class UUID
	{
	public:
		/// Generates a new random identifier.
		UUID();
		/// Wraps an existing value, for example one read from a scene file.
		UUID(uint64_t uuid);
		UUID(const UUID&) = default;

		/// The reserved "no object" identifier.
		static UUID Null() { return UUID(0); }

		/// False for the null identifier, which names no object.
		bool IsValid() const { return m_UUID != 0; }

		/// The 64-bit value, through which identifiers are compared and stored as numbers.
		operator uint64_t() const { return m_UUID; }

		/// Decimal string representation, as stored in serialized files.
		std::string ToString() const;
	private:
		uint64_t m_UUID;
	};

}

namespace std {

	template<typename T> struct hash;

	template<>
	struct hash<Strata::UUID>
	{
		/// Hashes the 64-bit value, so that identifiers can be keys of unordered containers.
		std::size_t operator()(const Strata::UUID& uuid) const
		{
			return hash<uint64_t>()((uint64_t)uuid);
		}
	};

}
