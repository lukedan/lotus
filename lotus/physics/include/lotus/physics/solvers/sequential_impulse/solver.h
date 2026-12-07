#pragma once

/// \file
/// The sequential impulse solver.

#include "lotus/physics/constraints/contact.h"
#include "lotus/physics/constraints/hinge.h"
#include "lotus/physics/constraints/pin.h"
#include "lotus/physics/constraints/spring.h"

namespace lotus::job_system {
	class manager;
}
namespace lotus::physics {
	class world;
}

namespace lotus::physics::solvers::sequential_impulse {
	/// The sequential impulse solver.
	class solver {
	public:
		/// Solves all contacts.
		void timestep(scalar delta_time, job_system::manager&);

		world *physics_world = nullptr; ///< The physics world.
		u32 num_substeps = 4;
		u32 num_velocity_iterations = 2; ///< The number of velocity iterations per time step.
		u32 num_position_iterations = 1; ///< The number of position iterations per time step.
		scalar baumgarte_stabilization = 0.0f; ///< Baumgarte stabilization coefficient.
		scalar position_iteration_coefficient = 0.2f; ///< Amount to correct for during a position iteration.
	private:
		/// Precomputed data and state for a contact constraint.
		struct _contact_constraint_data {
			/// Data about a single contact point.
			struct point_data {
				/// Zero initialization.
				point_data(zero_t) {
				}

				vec3 offset1 = zero; ///< Offset of the contact point from the first body's center of mass.
				vec3 offset2 = zero; ///< Offset of the contact point from the second body's center of mass.
				scalar inv_effective_mass_n = 0.0f; ///< Inverse effective mass along the normal.
				mat22s inv_effective_mass_t = zero; ///< Inverse effective mass along the tangent plane.
				scalar stabilization = 0.0f; ///< Baumgarte stabilization term.

				vec3 lambda = zero; ///< Total applied impulse.

				/// Applies lambda using the given relative velocity in tangent space, applies clamping, and returns
				/// the amount by which \ref lambda has changed.
				[[nodiscard]] vec3 update_lambda(vec3 tangential_velocity, const constraints::rigid_body_contact&);
				/// Applies an impulse that corresponds to the given delta lambda value.
				void apply_impulses_for_delta_lambda(
					vec3 delta_lambda, const constraints::rigid_body_contact&, const _contact_constraint_data&
				) const;
			};

			std::vector<point_data> points; ///< Data for all contact points.
			mat33s inverse_inertia1 = zero; ///< Rotated inverse inertia of the first body.
			mat33s inverse_inertia2 = zero; ///< Rotated inverse inertia of the second body.

			/// Zero initialization.
			_contact_constraint_data(zero_t) {
			}

			/// Precomputes velocity-independent information for the given contact constraint.
			void prepare(const constraints::rigid_body_contact&, scalar baumgarte_coeff, scalar collision_threshold);
			/// Iterates over all contact points and updates the impulse estimates and body velocities.
			void velocity_update(const constraints::rigid_body_contact&);
			/// Iterates over all contact points and updates body positions.
			void position_update(
				const constraints::rigid_body_contact&, scalar collision_threshold, scalar coefficient
			);
		};
		/// Precomputed data and state for a hinge constraint.
		struct _hinge_constraint_data {
			vec3 axis1 = zero; ///< Axis in world space on the first body.
			vec3 axis2 = zero; ///< Axis in world space on the second body.
			mat33s inverse_inertia1 = zero; ///< Rotated inverse inertia of the first body.
			mat33s inverse_inertia2 = zero; ///< Rotated inverse inertia of the second body.
			mat33s inv_effective_mass = zero; ///< Inverse effective mass.
			vec3 stabilization = zero; ///< Baumgarte stabilization term.

			vec3 lambda = zero; ///< Total applied torque.

			/// Zero initialization.
			_hinge_constraint_data(zero_t) {
			}

			/// Precomputes velocity-independent information for the given hinge constraint.
			void prepare(const constraints::hinge&, scalar baumgarte_coeff);
			/// Updates the torque estimate and body velocities.
			void velocity_update(const constraints::hinge&);
			/// Updates body rotations to satisfy the hinge constraint.
			void position_update(const constraints::hinge&, scalar coefficient);
			/// Applies impulses to the bodies corresponding to the given delta lambda value.
			void apply_impulses_for_delta_lambda(vec3 delta_lambda, const constraints::hinge&) const;
		};
		/// Precomputed data and state for a pin constraint.
		struct _pin_constraint_data {
			vec3 offset1 = zero; ///< Offset of the pin point from the first body's center of mass.
			vec3 offset2 = zero; ///< Offset of the pin point from the second body's center of mass.
			mat33s inverse_inertia1 = zero; ///< Rotated inverse inertia of the first body.
			mat33s inverse_inertia2 = zero; ///< Rotated inverse inertia of the second body.
			mat33s inv_effective_mass = zero; ///< Inverse effective mass.
			vec3 stabilization = zero; ///< Baumgarte stabilization term.

			vec3 lambda = zero; ///< Total applied impulse.

			/// Zero initialization.
			_pin_constraint_data(zero_t) {
			}

			/// Computes the effective mass.
			[[nodiscard]] static mat33s compute_effective_mass(
				mat33s inv_i1, mat33s inv_i2, scalar inv_m1, scalar inv_m2, vec3 o1, vec3 o2
			);

			/// Precomputes velocity-independent information for the given pin constraint.
			void prepare(const constraints::pin&, scalar baumgarte_coeff);
			/// Updates the impulse estimate and body velocities.
			void velocity_update(const constraints::pin&);
			/// Updates the positions of the bodies to satisfy the constraint.
			void position_update(const constraints::pin&, scalar coefficient);
			/// Applies impulses to the bodies corresponding to the given delta lambda value.
			void apply_impulses_for_delta_lambda(vec3 delta_lambda, const constraints::pin&) const;
		};
		struct _spring_constraint_data {
			vec3 offset1 = zero; ///< Offset of the attachment point from the first body's center of mass.
			vec3 offset2 = zero; ///< Offset of the attachment point from the second body's center of mass.
			mat33s inverse_inertia1 = zero; ///< Rotated inverse inertia of the first body.
			mat33s inverse_inertia2 = zero; ///< Rotated inverse inertia of the second body.
			vec3 normalized_offset = zero; ///< Normalized direction of the spring.
			scalar delta_x = 0.0f; ///< Length difference from rest state.
			scalar damping_term = 0.0f; ///< Term in the denominator related to damping.

			scalar lambda = 0.0f; ///< Total applied impulse.

			/// Zero initialization.
			_spring_constraint_data(zero_t) {
			}

			/// Precomputes velocity-independent information for the given spring constraint.
			void prepare(const constraints::spring&);
			/// Updates the impulse estimate and body velocities.
			void velocity_update(const constraints::spring&, scalar delta_time);
			/// Applies impulses to the bodies corresponding to the given delta lambda value.
			void apply_impulses_for_delta_lambda(scalar delta_lambda, const constraints::spring&) const;
		};

		/// Data for all constraints during the time step.
		struct _timestep_constarints {
			/// Allocates all constraint arrays.
			explicit _timestep_constarints(world&);

			std::vector<_contact_constraint_data> contacts; ///< Contact data.
			std::vector<_hinge_constraint_data> hinges; ///< Hinge data.
			std::vector<_pin_constraint_data> pins; ///< Pin data.
			std::vector<_spring_constraint_data> springs; ///< Spring data.
			world *physics_world = nullptr; ///< The physics world.

			/// Prepares all constraints for one substep.
			void prepare_all(scalar baumgarte);
			/// Applies stored impulses in all contacts onto the bodies.
			void apply_existing_impulses() const;
			/// Updates the velocities of all bodies once.
			void velocity_iteration(scalar delta_time);
			/// Updates the positions of all bodies once.
			void position_iteration(scalar collision_threshold, scalar coefficient);
		};

		/// Immediately Applies \p impulse to the \p body1, and \p -impulse to the second \p body2.
		static void _apply_impulses(
			body *body1, body *body2, mat33s inv_i1, mat33s inv_i2, vec3 off1, vec3 off2, vec3 impulse
		);
	};
}
