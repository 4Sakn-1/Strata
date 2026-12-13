#pragma once

#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <utility>

namespace Strata {

	/// Owning, movable block of raw bytes.
	///
	/// Used wherever the engine passes file contents or pixel data around. Copying is explicit
	/// (Buffer::Copy) so large allocations are never duplicated by accident.
	class Buffer
	{
	public:
		Buffer() = default;

		/// Allocates @p size uninitialized bytes.
		explicit Buffer(uint64_t size)
		{
			Allocate(size);
		}

		Buffer(const Buffer&) = delete;
		Buffer& operator=(const Buffer&) = delete;

		/// Takes over the bytes of @p other, which is left empty.
		Buffer(Buffer&& other) noexcept
			: m_Data(std::exchange(other.m_Data, nullptr)), m_Size(std::exchange(other.m_Size, 0))
		{
		}

		Buffer& operator=(Buffer&& other) noexcept
		{
			if (this != &other)
			{
				Release();
				m_Data = std::exchange(other.m_Data, nullptr);
				m_Size = std::exchange(other.m_Size, 0);
			}
			return *this;
		}

		~Buffer()
		{
			Release();
		}

		/// Creates a buffer holding a copy of @p size bytes starting at @p data.
		static Buffer Copy(const void* data, uint64_t size)
		{
			Buffer result(size);
			if (size > 0)
				std::memcpy(result.m_Data, data, size);
			return result;
		}

		/// Creates a buffer holding a copy of @p bytes.
		static Buffer Copy(std::span<const uint8_t> bytes)
		{
			return Copy(bytes.data(), bytes.size());
		}

		/// Releases the current contents and allocates @p size uninitialized bytes.
		void Allocate(uint64_t size)
		{
			Release();

			if (size == 0)
				return;

			m_Data = new uint8_t[size];
			m_Size = size;
		}

		/// Frees the memory. The buffer becomes empty.
		void Release()
		{
			delete[] m_Data;
			m_Data = nullptr;
			m_Size = 0;
		}

		/// Fills the buffer with zeros.
		void ZeroInitialize()
		{
			if (m_Data)
				std::memset(m_Data, 0, m_Size);
		}

		/// The first byte, or null when the buffer is empty.
		uint8_t* Data() { return m_Data; }
		/// Like Data, for reading.
		const uint8_t* Data() const { return m_Data; }
		/// The number of bytes the buffer holds; 0 when it is empty.
		uint64_t Size() const { return m_Size; }
		/// True when the buffer holds no bytes, as after Release or a move.
		bool Empty() const { return m_Size == 0; }

		/// Reinterprets the start of the buffer as a @p T.
		template<typename T>
		T* As()
		{
			return (T*)m_Data;
		}

		/// Like As, for reading. Null when the buffer is empty.
		template<typename T>
		const T* As() const
		{
			return (const T*)m_Data;
		}

		/// The bytes of the buffer, an empty span when there are none.
		std::span<uint8_t> AsSpan() { return std::span<uint8_t>(m_Data, m_Size); }
		/// Like AsSpan, for reading.
		std::span<const uint8_t> AsSpan() const { return std::span<const uint8_t>(m_Data, m_Size); }

		/// Views the contents as text. No terminator is assumed or required.
		std::string_view AsStringView() const { return std::string_view((const char*)m_Data, m_Size); }

		/// True when the buffer holds any bytes.
		explicit operator bool() const { return m_Data != nullptr; }
	private:
		uint8_t* m_Data = nullptr;
		uint64_t m_Size = 0;
	};

}
