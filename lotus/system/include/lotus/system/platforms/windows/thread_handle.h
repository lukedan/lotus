#pragma once

/// \file
/// Win32 thread handles.

#include <string>
#include <string_view>

#include <Windows.h>

namespace lotus::system::platforms::windows {
	/// A Win32 thread handle.
	struct thread_handle {
	protected:
		using native_handle_t = HANDLE; ///< Native handle type.

		/// Initializes the handle to empty.
		thread_handle(std::nullptr_t) : _handle(nullptr) {
		}

		/// Calls \p SetThreadDescription().
		void set_name(std::u8string_view);
		/// Calls \p GetThreadDescription().
		[[nodiscard]] std::u8string get_name() const;

		/// Returns the result of \p GetCurrentThread().
		static thread_handle current();

		/// Returns \ref _handle.
		[[nodiscard]] native_handle_t get_native_handle() const {
			return _handle;
		}
	private:
		native_handle_t _handle; ///< The handle.

		/// Initializes \ref _handle.
		explicit thread_handle(native_handle_t h) : _handle(h) {
		}
	};
}
