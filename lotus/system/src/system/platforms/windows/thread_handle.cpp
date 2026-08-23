#include "lotus/system/platforms/windows/thread_handle.h"

/// \file
/// Implementation of Win32 thread handles.

#include <processthreadsapi.h>

#include "lotus/system/platforms/windows/details.h"

namespace lotus::system::platforms::windows {
	void thread_handle::set_name(std::u8string_view name) {
		auto bookmark = get_scratch_bookmark();
		const auto wname = _details::u8string_to_wstring(name, bookmark.create_std_allocator<wchar_t>());
		_details::assert_win32(SetThreadDescription(_handle, wname.c_str()));
	}

	std::u8string thread_handle::get_name() const {
		PWSTR name;
		_details::assert_win32(GetThreadDescription(_handle, &name));
		std::u8string result = _details::wstring_to_u8string(name, std::allocator<char8_t>());
		_details::assert_win32(LocalFree(name) == nullptr);
		return result;
	}

	thread_handle thread_handle::current() {
		return thread_handle(GetCurrentThread());
	}
}
