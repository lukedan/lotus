#include "lotus/physics/solvers/sequential_impulse/solver.h"

/// \file
/// Implementation of the rigid body solver.

#include "lotus/collision/contact.h"
#include "lotus/utils/profiler.h"

#include "lotus/physics/world.h"

namespace lotus::physics::solvers::sequential_impulse {
#pragma region "Contact Constraints"
	vec3 solver::_contact_constraint_data::point_data::update_lambda(
		vec3 tangential_velocity, const constraints::rigid_body_contact &contact
	) {
		const vec3 old_lambda = lambda;
		const vec3 delta = -vec3(
			inv_effective_mass_n * tangential_velocity[0],
			inv_effective_mass_t * tangential_velocity.subvector<2>(1)
		);
		lambda += delta;

		// clamp normal impulse
		lambda[0] = std::min<scalar>(lambda[0], 0.0f) - stabilization * inv_effective_mass_n;

		// clamp friction impulse
		const scalar static_friction =
			std::min(contact.body1->material.static_friction, contact.body2->material.static_friction);
		const scalar dynamic_friction =
			std::min(contact.body1->material.dynamic_friction, contact.body2->material.dynamic_friction);
		const scalar max_static_friction_force = static_friction * std::max(0.0f, -lambda[0]);
		const vec2 tangential_force = lambda.subvector<2>(1);
		const scalar tangential_force_mag = tangential_force.norm();
		if (tangential_force_mag > max_static_friction_force) {
			const vec2 clamped_force =
				tangential_force * (dynamic_friction * std::max(0.0f, -lambda[0]) / tangential_force_mag);
			lambda.set_subvector(1, clamped_force);
		}

		return lambda - old_lambda;
	}

	void solver::_contact_constraint_data::point_data::apply_impulses_for_delta_lambda(
		vec3 delta_lambda, const constraints::rigid_body_contact &contact, const _contact_constraint_data &cdata
	) const {
		const vec3 impulse = contact.tangents.get_tangent_to_world_matrix() * delta_lambda;
		_apply_impulses(
			contact.body1,
			contact.body2,
			cdata.inverse_inertia1,
			cdata.inverse_inertia2,
			offset1,
			offset2,
			impulse
		);
	}


	void solver::_contact_constraint_data::prepare(
		const constraints::rigid_body_contact &contact, scalar baumgarte_coeff, scalar collision_threshold
	) {
		const scalar sum_inv_mass = contact.body1->properties.inverse_mass + contact.body2->properties.inverse_mass;

		const mat33s rot1 = contact.body1->state.position.orientation.into_rotation_matrix();
		const mat33s rot2 = contact.body2->state.position.orientation.into_rotation_matrix();
		inverse_inertia1 = rot1 * contact.body1->properties.inverse_inertia * rot1.transposed();
		inverse_inertia2 = rot2 * contact.body2->properties.inverse_inertia * rot2.transposed();

		points.resize(contact.contact_points.size(), zero);
		for (usize cpi = 0; cpi < contact.contact_points.size(); ++cpi) {
			const constraints::rigid_body_contact::point &point = contact.contact_points[cpi];
			point_data &pdata = points[cpi];
			pdata.offset1 = contact.body1->state.position.orientation.rotate(point.local_position1);
			pdata.offset2 = contact.body2->state.position.orientation.rotate(point.local_position2);
			{ // compute normal effective mass
				const scalar inv_m1 = contact.body1->properties.inverse_mass;
				const scalar inv_m2 = contact.body2->properties.inverse_mass;
				const vec3 n = contact.tangents.normal;
				const vec3 sum_inertia_term =
					inverse_inertia1 * vec::cross(vec::cross(pdata.offset1, n), pdata.offset1) +
					inverse_inertia2 * vec::cross(vec::cross(pdata.offset2, n), pdata.offset2);
				pdata.inv_effective_mass_n = 1.0f / (inv_m1 + inv_m2 + vec::dot(sum_inertia_term, n));
			}
			{ // compute tangential effective mass
				const matrix<3, 2, scalar> n =
					mat::concat_columns(contact.tangents.tangent, contact.tangents.bitangent);
				const mat33s r1x = vec::cross_matrix(pdata.offset1);
				const mat33s r2x = vec::cross_matrix(pdata.offset2);
				const mat33s sum_inertia_term =
					r1x * contact.body1->properties.inverse_inertia * r1x +
					r2x * contact.body2->properties.inverse_inertia * r2x;
				pdata.inv_effective_mass_t =
					(sum_inv_mass * mat22s::identity() - n.transposed() * sum_inertia_term * n).inverse();
			}
			const scalar penetration_depth = std::max(0.0f, vec::dot(
				contact.tangents.normal,
				(contact.body1->state.position.position + pdata.offset1) -
				(contact.body2->state.position.position + pdata.offset2)
			) - collision_threshold);
			pdata.stabilization = baumgarte_coeff * penetration_depth;
		}
	}

	void solver::_contact_constraint_data::velocity_update(const constraints::rigid_body_contact &contact) {
		for (usize cpi = 0; cpi < points.size(); ++cpi) {
			point_data &pdata = points[cpi];

			const vec3 rel_velocity =
				contact.body1->state.velocity.get_velocity_at(pdata.offset1) -
				contact.body2->state.velocity.get_velocity_at(pdata.offset2);
			const vec3 tangential_velocity = contact.tangents.get_world_to_tangent_matrix() * rel_velocity;
			const vec3 delta_lambda = pdata.update_lambda(tangential_velocity, contact);
			pdata.apply_impulses_for_delta_lambda(delta_lambda, contact, *this);
		}
	}

	void solver::_contact_constraint_data::position_update(
		const constraints::rigid_body_contact &contact, scalar contact_threshold, scalar coefficient
	) {
		const vec3 p1 = contact.body1->state.position.position;
		const vec3 p2 = contact.body2->state.position.position;
		const uquats q1 = contact.body1->state.position.orientation;
		const uquats q2 = contact.body2->state.position.orientation;
		const vec3 n = contact.tangents.normal;

		vec3 sum_dp1 = zero;
		vec3 sum_dq1 = zero;
		vec3 sum_dq2 = zero;
		for (usize cpi = 0; cpi < contact.contact_points.size(); ++cpi) {
			const constraints::rigid_body_contact::point &pt = contact.contact_points[cpi];
			const point_data &ptdata = points[cpi];
			const vec3 r1 = q1.rotate(pt.local_position1);
			const vec3 r2 = q2.rotate(pt.local_position2);
			const vec3 d = p1 + r1 - (p2 + r2);
			const scalar pen_depth = vec::dot(n, d) - contact_threshold;
			if (pen_depth < 0.0f) {
				continue;
			}
			const vec3 r1xn1 = vec::cross(pt.local_position1, q1.inverse().rotate(n));
			const vec3 r2xn2 = vec::cross(pt.local_position2, q2.inverse().rotate(n));
			const scalar effective_mass =
				contact.body1->properties.inverse_mass +
				contact.body2->properties.inverse_mass +
				(r1xn1.transposed() * contact.body1->properties.inverse_inertia * r1xn1)[0] +
				(r2xn2.transposed() * contact.body2->properties.inverse_inertia * r2xn2)[0];
			const scalar magnitude = pen_depth * coefficient / effective_mass;
			const vec3 p = n * magnitude;
			sum_dp1 += p;
			sum_dq1 += vec::cross(r1, p);
			sum_dq2 -= vec::cross(r2, p);
		}

		if (contact.body1->properties.inverse_mass > 0.0f) {
			const body_properties &props = contact.body1->properties;
			contact.body1->state.position.position -= sum_dp1 * props.inverse_mass;
			contact.body1->state.position.orientation = quatu::normalize(
				q1 - 0.5f * q1 * quat::from_vec3_xyz(props.inverse_inertia * q1.inverse().rotate(sum_dq1))
			);
		}
		if (contact.body2->properties.inverse_mass > 0.0f) {
			const body_properties &props = contact.body2->properties;
			contact.body2->state.position.position += sum_dp1 * props.inverse_mass;
			contact.body2->state.position.orientation = quatu::normalize(
				q2 - 0.5f * q2 * quat::from_vec3_xyz(props.inverse_inertia * q2.inverse().rotate(sum_dq2))
			);
		}
	}
#pragma endregion


#pragma region "Hinge Constraints"
	void solver::_hinge_constraint_data::prepare(const constraints::hinge &hinge, scalar baumgarte_coeff) {
		axis1 = hinge.get_global_axis1();
		axis2 = hinge.get_global_axis2();
		inverse_inertia1 = hinge.body1 ? hinge.body1->get_rotated_inverse_inertia() : zero;
		inverse_inertia2 = hinge.body2 ? hinge.body2->get_rotated_inverse_inertia() : zero;

		const mat33s sum_r_invi =
			vec::cross_matrix(axis1) * inverse_inertia1 +
			vec::cross_matrix(axis2) * inverse_inertia2;
		// TODO use sum of inverse mass to modulate regularization term?
		inv_effective_mass =
			(sum_r_invi.transposed() * sum_r_invi + mat33s::identity()).inverse() * sum_r_invi.transposed();
		stabilization = baumgarte_coeff * (axis1 - axis2);
	}

	void solver::_hinge_constraint_data::velocity_update(const constraints::hinge &hinge) {
		const vec3 rel_velocity =
			vec::cross(hinge.body1 ? hinge.body1->state.velocity.angular : zero, axis1) -
			vec::cross(hinge.body2 ? hinge.body2->state.velocity.angular : zero, axis2);
		const vec3 delta_lambda = inv_effective_mass * (rel_velocity + stabilization);
		lambda += delta_lambda;
		apply_impulses_for_delta_lambda(delta_lambda, hinge);
	}

	void solver::_hinge_constraint_data::position_update(const constraints::hinge &hinge, scalar coefficient) {
		const uquats q1 = hinge.body1 ? hinge.body1->state.position.orientation : uquats::identity();
		const uquats q2 = hinge.body2 ? hinge.body2->state.position.orientation : uquats::identity();
		const vec3 a1 = q1.rotate(hinge.local_axis1);
		const vec3 a2 = q2.rotate(hinge.local_axis2);
		const vec3 d = vec::cross(a1, a2);
		const scalar d2 = d.squared_norm();
		if (d2 < 1e-6f) {
			return;
		}
		const vec3 n1 = q1.inverse().rotate(d);
		const vec3 n2 = q2.inverse().rotate(d);
		const scalar effective_mass = (
			(hinge.body1 ? (n1.transposed() * hinge.body1->properties.inverse_inertia * n1)[0] : 0.0f) +
			(hinge.body2 ? (n2.transposed() * hinge.body2->properties.inverse_inertia * n2)[0] : 0.0f)
		) / d2;
		const vec3 p = vec::cross(a1, a2) * coefficient / effective_mass;
		if (hinge.body1) {
			const body_properties &props = hinge.body1->properties;
			hinge.body1->state.position.orientation = quatu::normalize(
				q1 + 0.5f * q1 * quat::from_vec3_xyz(props.inverse_inertia * q1.inverse().rotate(p))
			);
		}
		if (hinge.body2) {
			const body_properties &props = hinge.body2->properties;
			hinge.body2->state.position.orientation = quatu::normalize(
				q2 - 0.5f * q2 * quat::from_vec3_xyz(props.inverse_inertia * q2.inverse().rotate(p))
			);
		}
	}

	void solver::_hinge_constraint_data::apply_impulses_for_delta_lambda(
		vec3 delta_lambda, const constraints::hinge &hinge
	) const {
		if (hinge.body1) {
			hinge.body1->state.velocity.angular += inverse_inertia1 * delta_lambda;
		}
		if (hinge.body2) {
			hinge.body2->state.velocity.angular += inverse_inertia2 * -delta_lambda;
		}
	}
#pragma endregion


#pragma region "Pin Constraints"
	mat33s solver::_pin_constraint_data::compute_effective_mass(
		mat33s inv_i1, mat33s inv_i2, scalar inv_m1, scalar inv_m2, vec3 o1, vec3 o2
	) {
		const mat33s r1x = vec::cross_matrix(o1);
		const mat33s r2x = vec::cross_matrix(o2);
		return mat33s::identity() * (inv_m1 + inv_m2) - r1x * inv_i1 * r1x - r2x * inv_i2 * r2x;
	}

	void solver::_pin_constraint_data::prepare(const constraints::pin &pin, scalar baumgarte_coeff) {
		if (pin.body1) {
			offset1 = pin.body1->state.position.orientation.rotate(pin.local_position1);
			inverse_inertia1 = pin.body1->get_rotated_inverse_inertia();
		} else {
			offset1 = pin.local_position1;
		}
		if (pin.body2) {
			offset2 = pin.body2->state.position.orientation.rotate(pin.local_position2);
			inverse_inertia2 = pin.body2->get_rotated_inverse_inertia();
		} else {
			offset2 = pin.local_position2;
		}
		inv_effective_mass = compute_effective_mass(
			inverse_inertia1,
			inverse_inertia2,
			pin.body1 ? pin.body1->properties.inverse_mass : 0.0f,
			pin.body2 ? pin.body2->properties.inverse_mass : 0.0f,
			offset1,
			offset2
		).inverse();
		const vec3 diff = pin.get_global_position1() - pin.get_global_position2();
		stabilization = diff * baumgarte_coeff;
	}

	void solver::_pin_constraint_data::velocity_update(const constraints::pin &pin) {
		const vec3 rel_velocity =
			(pin.body1 ? pin.body1->state.velocity.get_velocity_at(offset1) : zero) -
			(pin.body2 ? pin.body2->state.velocity.get_velocity_at(offset2) : zero);

		const vec3 delta_lambda = inv_effective_mass * -(rel_velocity + stabilization);
		lambda += delta_lambda;
		apply_impulses_for_delta_lambda(delta_lambda, pin);
	}

	void solver::_pin_constraint_data::position_update(const constraints::pin &pin, scalar coefficient) {
		const uquats q1 = pin.body1 ? pin.body1->state.position.orientation : uquats::identity();
		const uquats q2 = pin.body2 ? pin.body2->state.position.orientation : uquats::identity();
		const vec3 r1 = q1.rotate(pin.local_position1);
		const vec3 r2 = q2.rotate(pin.local_position2);
		const vec3 global_pos1 = pin.body1 ? pin.body1->state.position.position + r1 : r1;
		const vec3 global_pos2 = pin.body2 ? pin.body2->state.position.position + r2 : r2;
		const vec3 d = global_pos1 - global_pos2;
		const scalar d2 = d.squared_norm();
		if (d2 < 1e-6f) {
			return;
		}
		const vec3 r1xd1 = vec::cross(pin.local_position1, q1.inverse().rotate(d));
		const vec3 r2xd2 = vec::cross(pin.local_position2, q2.inverse().rotate(d));
		const scalar effective_mass =
			(pin.body1 ? pin.body1->properties.inverse_mass : 0.0f) +
			(pin.body2 ? pin.body2->properties.inverse_mass : 0.0f) +
			(
				(pin.body1 ? (r1xd1.transposed() * pin.body1->properties.inverse_inertia * r1xd1)[0] : 0.0f) +
				(pin.body2 ? (r2xd2.transposed() * pin.body2->properties.inverse_inertia * r2xd2)[0] : 0.0f)
			) / d2;
		const vec3 p = d * coefficient / effective_mass;
		if (pin.body1 && pin.body1->properties.inverse_mass > 0.0f) {
			const body_properties &props = pin.body1->properties;
			pin.body1->state.position.position -= p * props.inverse_mass;
			pin.body1->state.position.orientation = quatu::normalize(
				q1 - 0.5f * q1 * quat::from_vec3_xyz(props.inverse_inertia * q1.inverse().rotate(vec::cross(r1, p)))
			);
		}
		if (pin.body2 && pin.body2->properties.inverse_mass > 0.0f) {
			const body_properties &props = pin.body2->properties;
			pin.body2->state.position.position += p * props.inverse_mass;
			pin.body2->state.position.orientation = quatu::normalize(
				q2 + 0.5f * q2 * quat::from_vec3_xyz(props.inverse_inertia * q2.inverse().rotate(vec::cross(r2, p)))
			);
		}
	}

	void solver::_pin_constraint_data::apply_impulses_for_delta_lambda(
		vec3 delta_lambda, const constraints::pin &pin
	) const {
		_apply_impulses(pin.body1, pin.body2, inverse_inertia1, inverse_inertia2, offset1, offset2, delta_lambda);
	}
#pragma endregion


#pragma region "Spring Constraints"
	void solver::_spring_constraint_data::prepare(const constraints::spring &spring) {
		offset1 = spring.body1 ? spring.body1->state.position.orientation.rotate(spring.local_position1) : zero;
		offset2 = spring.body2 ? spring.body2->state.position.orientation.rotate(spring.local_position2) : zero;
		inverse_inertia1 = spring.body1 ? spring.body1->get_rotated_inverse_inertia() : zero;
		inverse_inertia2 = spring.body2 ? spring.body2->get_rotated_inverse_inertia() : zero;
		const vec3 offset =
			(spring.body1 ? spring.body1->state.position.position + offset1 : offset1) -
			(spring.body2 ? spring.body2->state.position.position + offset2 : offset2);
		delta_x = offset.norm() - spring.initial_length;
		normalized_offset = vecu::normalize(offset);

		damping_term = 0.0f;
		if (spring.damping > 0.0f) {
			mat33s sum_inertia_terms = zero;
			if (spring.body1) {
				damping_term += spring.body1->properties.inverse_mass;
				const mat33s r1x = vec::cross_matrix(offset1);
				sum_inertia_terms += r1x * inverse_inertia1 * r1x;
			}
			if (spring.body2) {
				damping_term += spring.body2->properties.inverse_mass;
				const mat33s r2x = vec::cross_matrix(offset2);
				sum_inertia_terms += r2x * inverse_inertia2 * r2x;
			}
			damping_term -= (normalized_offset.transposed() * sum_inertia_terms * normalized_offset)[0];
			damping_term *= spring.damping;
		}
	}

	void solver::_spring_constraint_data::velocity_update(const constraints::spring &spring, scalar delta_time) {
		scalar new_lambda = 0.0f;

		// spring term
		const scalar stiffness = delta_x > 0.0f ? spring.stretched_stiffness : spring.compressed_stiffness;
		new_lambda += stiffness * delta_x;

		// damping term
		if (spring.damping > 0.0f) {
			vec3 rel_velocity = zero;
			if (spring.body1) {
				const body_velocity &v1 = spring.body1->state.velocity;
				rel_velocity += v1.linear + vec::cross(v1.angular, offset1);
			}
			if (spring.body2) {
				const body_velocity &v2 = spring.body2->state.velocity;
				rel_velocity -= v2.linear + vec::cross(v2.angular, offset2);
			}
			new_lambda += spring.damping * vec::dot(normalized_offset, rel_velocity);
		}

		new_lambda *= delta_time / (-damping_term * delta_time - 1.0f);

		apply_impulses_for_delta_lambda(new_lambda - lambda, spring);
		lambda = new_lambda;
	}

	void solver::_spring_constraint_data::apply_impulses_for_delta_lambda(
		scalar delta_lambda, const constraints::spring &spring
	) const {
		const vec3 impulse = delta_lambda * normalized_offset;
		_apply_impulses(spring.body1, spring.body2, inverse_inertia1, inverse_inertia2, offset1, offset2, impulse);
	}
#pragma endregion


	void solver::timestep(scalar full_dt, job_system::manager &job_man) {
		profiler::scope p1;

		const scalar substep_dt = full_dt / static_cast<scalar>(num_substeps);
		const scalar baumgarte_coeff = baumgarte_stabilization;

		physics_world->update_contact_constraints(job_man);

		_timestep_constarints constraints(*physics_world);

		for (u32 substep = 0; substep < num_substeps; ++substep) {
			// advect
			for (const std::unique_ptr<world::body_data> &body_data : physics_world->get_bodies()) {
				body &b = body_data->this_body;
				if (substep == 0) {
					b.state.velocity.linear += b.applied_impulse * b.properties.inverse_mass;
					b.state.velocity.angular += b.state.position.orientation.rotate(
						b.properties.inverse_inertia *
						b.state.position.orientation.conjugate().rotate(b.applied_torque)
					);
					b.applied_impulse = zero;
					b.applied_torque = zero;
				}

				b.velocity_integration(substep_dt, physics_world->gravity, zero);
			}

			constraints.prepare_all(baumgarte_coeff);

			if (substep > 0) {
				constraints.apply_existing_impulses();
			}

			for (u32 iter = 0; iter < num_velocity_iterations; ++iter) {
				constraints.velocity_iteration(substep_dt);
			}

			for (const std::unique_ptr<world::body_data> &body_data : physics_world->get_bodies()) {
				body &b = body_data->this_body;
				if (b.properties.inverse_mass > 0.0f) {
					b.position_integration(substep_dt);
				}
			}

			for (u32 iter = 0; iter < num_position_iterations; ++iter) {
				constraints.position_iteration(physics_world->collision_threshold, position_iteration_coefficient);
			}
		}

		for (const std::unique_ptr<world::body_data> &body_data : physics_world->get_bodies()) {
			if (body_data->this_body.properties.inverse_mass > 0.0f) {
				physics_world->on_body_moved(body_data.get());
			}
		}
	}

	void solver::_apply_impulses(
		body *body1, body *body2, mat33s inv_i1, mat33s inv_i2, vec3 off1, vec3 off2, vec3 impulse
	) {
		if (body1) {
			body1->state.velocity.linear += body1->properties.inverse_mass * impulse;
			body1->state.velocity.angular += inv_i1 * vec::cross(off1, impulse);
		}
		if (body2) {
			body2->state.velocity.linear += body2->properties.inverse_mass * -impulse;
			body2->state.velocity.angular += inv_i2 * vec::cross(off2, -impulse);
		}
	}


	solver::_timestep_constarints::_timestep_constarints(world &w) :
		contacts(w.get_num_contacts(), zero),
		hinges(w.get_num_hinges(), zero),
		pins(w.get_num_pins(), zero),
		springs(w.get_num_springs(), zero),
		physics_world(&w) {
	}

	void solver::_timestep_constarints::prepare_all(scalar baumgarte) {
		profiler::scope p;

		usize contact_index = 0;
		physics_world->for_each_contact([&](const constraints::rigid_body_contact &contact) {
			contacts[contact_index].prepare(
				contact, baumgarte, physics_world->collision_threshold
			);
			++contact_index;
		});
		for (usize hi = 0; hi < physics_world->hinges.size(); ++hi) {
			hinges[hi].prepare(physics_world->hinges[hi], baumgarte);
		}
		for (usize pni = 0; pni < physics_world->pins.size(); ++pni) {
			pins[pni].prepare(physics_world->pins[pni], baumgarte);
		}
		for (usize si = 0; si < physics_world->springs.size(); ++si) {
			springs[si].prepare(physics_world->springs[si]);
		}
	}

	void solver::_timestep_constarints::apply_existing_impulses() const {
		profiler::scope p;

		usize contact_index = 0;
		physics_world->for_each_contact([&](const constraints::rigid_body_contact &contact) {
			const _contact_constraint_data &cdata = contacts[contact_index];
			for (const _contact_constraint_data::point_data &point : cdata.points) {
				point.apply_impulses_for_delta_lambda(point.lambda, contact, cdata);
			}
			++contact_index;
		});
		for (usize hi = 0; hi < physics_world->hinges.size(); ++hi) {
			const constraints::hinge &hinge = physics_world->hinges[hi];
			const _hinge_constraint_data &hdata = hinges[hi];
			hdata.apply_impulses_for_delta_lambda(hdata.lambda, hinge);
		}
		for (usize pni = 0; pni < physics_world->pins.size(); ++pni) {
			const constraints::pin &pin = physics_world->pins[pni];
			const _pin_constraint_data &pdata = pins[pni];
			pdata.apply_impulses_for_delta_lambda(pdata.lambda, pin);
		}
		for (usize si = 0; si < physics_world->springs.size(); ++si) {
			const constraints::spring &spring = physics_world->springs[si];
			const _spring_constraint_data &sdata = springs[si];
			sdata.apply_impulses_for_delta_lambda(sdata.lambda, spring);
		}
	}

	void solver::_timestep_constarints::velocity_iteration(scalar delta_time) {
		profiler::scope p;

		{
			usize ci = 0;
			physics_world->for_each_contact([&](const constraints::rigid_body_contact &contact) {
				contacts[ci].velocity_update(contact);
				++ci;
			});
		}
		for (usize ci = 0; ci < physics_world->hinges.size(); ++ci) {
			hinges[ci].velocity_update(physics_world->hinges[ci]);
		}
		for (usize ci = 0; ci < physics_world->pins.size(); ++ci) {
			pins[ci].velocity_update(physics_world->pins[ci]);
		}
		for (usize ci = 0; ci < physics_world->springs.size(); ++ci) {
			springs[ci].velocity_update(physics_world->springs[ci], delta_time);
		}
	}

	void solver::_timestep_constarints::position_iteration(scalar collision_threshold, scalar coefficient) {
		profiler::scope p;

		{
			u32 ci = 0;
			physics_world->for_each_contact([&](const constraints::rigid_body_contact &contact) {
				contacts[ci].position_update(contact, collision_threshold, coefficient);
				++ci;
			});
		}
		for (usize ci = 0; ci < physics_world->hinges.size(); ++ci) {
			hinges[ci].position_update(physics_world->hinges[ci], coefficient);
		}
		for (usize ci = 0; ci < physics_world->pins.size(); ++ci) {
			pins[ci].position_update(physics_world->pins[ci], coefficient);
		}
	}
}
