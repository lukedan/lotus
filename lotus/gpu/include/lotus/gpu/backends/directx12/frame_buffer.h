#pragma once

/// \file
/// DirectX 12 swap chains.

#include <array>

#include <dxgi1_4.h>

#include "details.h"
#include "resources.h"

namespace lotus::gpu::backends::directx12 {
	class command_list;
	class command_queue;
	class context;
	class device;
	class fence;


	/// A \p IDXGISwapChain1.
	class swap_chain {
		friend context;
		friend command_queue;
		friend device;
	protected:
		/// Creates an empty object.
		swap_chain(std::nullptr_t) {
		}

		/// Returns whether this object contains a valid swap chain.
		[[nodiscard]] bool is_valid() const {
			return _swap_chain;
		}
	private:
		_details::com_ptr<IDXGISwapChain3> _swap_chain; ///< The swap chain.
		std::vector<fence> _notify_fence; ///< Fences to notify when an image is presented.
	};

	/// A number of \p D3D12_CPU_DESCRIPTOR_HANDLE objects that are used for color and depth-stencil descriptors.
	class frame_buffer {
		friend command_list;
		friend device;
	public:
		/// Destroys all descriptors.
		~frame_buffer();
	protected:
		/// Creates an empty object.
		frame_buffer(std::nullptr_t) : _depth_stencil_format(DXGI_FORMAT_UNKNOWN) {
		}
		/// Move construction.
		frame_buffer(frame_buffer&&) noexcept;
		/// Move assignment.
		frame_buffer &operator=(frame_buffer&&) noexcept;
	private:
		// TODO allocator
		_details::descriptor_range _color         = nullptr; ///< Color descriptors.
		_details::descriptor_range _depth_stencil = nullptr; ///< Depth stencil descriptor.
		device *_device = nullptr; ///< The device that created this object.
		std::vector<DXGI_FORMAT> _color_formats; ///< Format of all color render targets.
		DXGI_FORMAT _depth_stencil_format; ///< Format of the depth-stencil render target.

		/// Initializes \ref _device.
		explicit frame_buffer(device &dev) : _device(&dev) {
		}

		/// Frees all descriptors.
		void _free();
	};
}
