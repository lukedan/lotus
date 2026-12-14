#pragma once

/// \file
/// Dampled oscillator utilities.

#include <cmath>

#include "lotus/common.h"
#include "lotus/types.h"

namespace lotus::damped_oscillator {
	/// Derived properties of a damped oscillator.
	template <typename T> struct derived_properties {
		/// Zero initialization.
		derived_properties(zero_t) {
		}

		T undamped_frequency = 0; ///< Undamped frequency.
		T damping_ratio = 0; ///< Damping ratio.

		/// Returns the actual under damped frequency of an underdamped oscillator. Only valid if \ref damping_ratio
		/// is less than one.
		[[nodiscard]] constexpr T get_underdamped_frequency() const {
			return undamped_frequency * std::sqrt(1 - damping_ratio * damping_ratio);
		}
		/// Returns the under damped exponential decay of an underdamped oscillator. Only valid if \ref damping_ratio
		/// is less than one.
		[[nodiscard]] constexpr T get_underdamped_exponential_decay() const {
			return undamped_frequency * damping_ratio;
		}
	};
	/// Basic properties of a damped oscillator.
	template <typename T> struct properties {
		/// Zero initialization.
		properties(zero_t) {
		}

		T mass = 0; ///< Mass of the oscillator.
		T stiffness = 0; ///< Stiffness.
		T damping_coefficient = 0; ///< Damping coefficient.

		/// Computes derived properties of this oscillator.
		[[nodiscard]] constexpr derived_properties<T> compute_derived_properties() const {
			const T sqrt_mk = std::sqrt(mass * stiffness);
			derived_properties<T> result = zero;
			result.undamped_frequency = sqrt_mk / mass;
			result.damping_ratio      = damping_coefficient / (2 * sqrt_mk);
			return result;
		}
	};
}
