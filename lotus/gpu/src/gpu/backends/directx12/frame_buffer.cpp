#include "lotus/gpu/backends/directx12/frame_buffer.h"

/// \file
/// Implementation of DirectX 12 swap chains.

#include "lotus/gpu/backends/directx12/device.h"

namespace lotus::gpu::backends::directx12 {
	frame_buffer::~frame_buffer() {
		_free();
	}

	frame_buffer::frame_buffer(frame_buffer &&src) noexcept :
		_color(std::move(src._color)), _depth_stencil(std::move(src._depth_stencil)),
		_device(std::exchange(src._device, nullptr)),
		_color_formats(std::move(src._color_formats)), _depth_stencil_format(src._depth_stencil_format) {
	}

	frame_buffer &frame_buffer::operator=(frame_buffer &&src) noexcept {
		_free();
		_device = std::exchange(src._device, nullptr);
		_color = std::move(src._color);
		_depth_stencil = std::move(src._depth_stencil);
		_color_formats = std::move(src._color_formats);
		_depth_stencil_format = src._depth_stencil_format;
		return *this;
	}

	void frame_buffer::_free() {
		if (_device) {
			if (!_color.is_empty()) {
				_device->_rtv_descriptors.free(std::move(_color));
			}
			if (!_depth_stencil.is_empty()) {
				_device->_dsv_descriptors.free(std::move(_depth_stencil));
			}
		}
	}
}
