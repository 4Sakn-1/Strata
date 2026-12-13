#pragma once

#include "Strata/Core/Base.h"

#include <nvrhi/nvrhi.h>

#include <array>
#include <unordered_map>

namespace Strata {

	/// Caches binding sets keyed by the resources they bind.
	///
	/// Creating a binding set allocates a descriptor set, which is too slow to do for every
	/// draw. A cached set holds strong references to its resources, so a key can never be
	/// reused for different resources while its entry exists. Entries that have not been used
	/// for a while are dropped, which is also what finally releases destroyed textures.
	class BindingSetCache
	{
	public:
		using Key = std::array<nvrhi::IResource*, 3>;

		/// Returns the cached binding set for @p key, or null. Marks the entry as used.
		nvrhi::IBindingSet* Find(const Key& key, uint64_t frame)
		{
			auto it = m_Entries.find(key);
			if (it == m_Entries.end())
				return nullptr;

			it->second.LastUsedFrame = frame;
			return it->second.BindingSet;
		}

		/// Caches @p bindingSet for @p key, in place of an earlier one, as used in @p frame.
		void Insert(const Key& key, const nvrhi::BindingSetHandle& bindingSet, uint64_t frame)
		{
			m_Entries[key] = { bindingSet, frame };
		}

		/// Drops entries that were last used more than @p maxUnusedFrames frames ago.
		void Collect(uint64_t frame, uint64_t maxUnusedFrames = 120)
		{
			for (auto it = m_Entries.begin(); it != m_Entries.end();)
			{
				if (frame - it->second.LastUsedFrame > maxUnusedFrames)
					it = m_Entries.erase(it);
				else
					++it;
			}
		}

		/// Drops every entry, and with it the references its set holds to its resources.
		void Clear() { m_Entries.clear(); }
		/// Number of cached binding sets.
		size_t Size() const { return m_Entries.size(); }
	private:
		/// A cached set and the frame it was last used in, which Collect compares.
		struct Entry
		{
			nvrhi::BindingSetHandle BindingSet;
			uint64_t LastUsedFrame = 0;
		};

		/// Hashes a key by the addresses of its resources, in order.
		struct KeyHash
		{
			/// Combines the hashes of the pointers of @p key.
			size_t operator()(const Key& key) const
			{
				size_t hash = 0;
				for (const nvrhi::IResource* resource : key)
					hash = hash * 31 + std::hash<const void*>()(resource);
				return hash;
			}
		};

		std::unordered_map<Key, Entry, KeyHash> m_Entries;
	};

}
