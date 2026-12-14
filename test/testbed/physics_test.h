#pragma once

#include "test.h"

class physics_test : public test {
public:
	using solver_variant = std::variant<
		lotus::physics::solvers::sequential_impulse::solver,
		lotus::physics::solvers::avbd::solver,
		lotus::physics::solvers::xpbd::solver
	>;
	struct solver_creator {
		const char *name;
		void (*creator)(solver_variant&);
	};
	constexpr static std::array<solver_creator, 3> solver_creators = { {
		{ "Sequential Impulse", [](solver_variant &v) { v.emplace<lotus::physics::solvers::sequential_impulse::solver>(); } },
		{ "AVBD", [](solver_variant &v) { v.emplace<lotus::physics::solvers::avbd::solver>(); } },
		{ "XPBD", [](solver_variant &v) { v.emplace<lotus::physics::solvers::xpbd::solver>(); } },
	} };

	explicit physics_test(test_context &tctx) : test(tctx) {
	}

	void timestep(scalar dt) override {
		test::timestep(dt);
		std::visit(
			[this, dt](auto &solver) {
				solver.timestep(dt, *_get_test_context().job_manager);
			},
			_solver
		);
	}

	void render(
		lotus::renderer::context &ctx, lotus::renderer::context::queue &q,
		lotus::renderer::constant_uploader &uploader,
		lotus::renderer::recorded_resources::swap_chain swap_chain, cvec2u32 size
	) override {
		std::visit(
			[this](const auto &solver) {
				_render.draw_system(solver);
			},
			_solver
		);
		_render.flush(ctx, q, uploader, swap_chain, size);
	}

	void soft_reset() override {
		test::soft_reset();

		_world = lotus::physics::world();
		std::visit(
			[this]<typename Solver>(Solver &solver) {
				Solver old_solver = std::exchange(solver, Solver());
				_copy_settings_to(solver, old_solver);
				solver.physics_world = &_world;
			},
			_solver
		);

		_render = debug_render();
		_render.ctx = &_get_test_context();

		{
			auto [bullet_poly, bullet_poly_props] = create_box_shape(vec3::filled(_bullet_size));
			_bullet_shape = lotus::collision::shape::create(std::move(bullet_poly));
			_bullet_properties = bullet_poly_props.get_body_properties(_bullet_density);
		}
	}

	void gui() override {
		test::gui();

		if (ImGui::BeginCombo("Solver", solver_creators[_solver.index()].name)) {
			for (usize i = 0; i < solver_creators.size(); ++i) {
				const solver_creator &creator = solver_creators[i];
				if (ImGui::Selectable(creator.name, i == _solver.index())) {
					creator.creator(_solver);
					soft_reset();
				}
			}
			ImGui::EndCombo();
		}
		std::visit(
			[this](auto &solver) {
				_solver_gui(solver);
			},
			_solver
		);
		u32 num_contacts = 0;
		for (const lotus::physics::world::overlap_data &overlap : _world.get_overlaps()) {
			if (overlap.contact) {
				++num_contacts;
			}
		}
		ImGui_SliderT("AABB Prediction", &_world.aabb_prediction, 0.0f, 1.0f);
		ImGui::Text("Overlaps: %u", static_cast<u32>(_world.get_overlaps().size()));
		ImGui::Text("Contacts: %u", num_contacts);
		ImGui::Checkbox("Multithreaded", &_world.multithreaded);

		ImGui::Separator();
		ImGui::SliderFloat("Bullet Velocity", &_bullet_velocity, 0.0f, 50.0f);
		if (ImGui::Button("Shoot")) {
			_shoot_bullet();
		}
	}

	void on_key_down(lotus::system::window_events::key_down &kd) override {
		if (kd.key_code == lotus::system::key::space) {
			_shoot_bullet();
		}
	}
protected:
	lotus::physics::world _world;
	solver_variant _solver;
	debug_render _render;

	void _shoot_bullet() {
		auto material = lotus::physics::material_properties(_bullet_static_friction, _bullet_dynamic_friction, _bullet_restitution);
		_world.add_body(lotus::physics::body::create(
			_bullet_shape,
			material,
			_bullet_properties,
			lotus::physics::body_state::from_position_velocity(
				_get_test_context().camera_params.position.into<scalar>(),
				uquats::identity(),
				(_get_test_context().camera.unit_forward * _bullet_velocity).into<scalar>()
			)
		));
	}
private:
	lotus::collision::shape _bullet_shape;
	lotus::physics::body_properties _bullet_properties = lotus::uninitialized;
	f32 _bullet_size = 1.0f;
	f32 _bullet_velocity = 50.0f;
	f32 _bullet_density = 1.0f;
	f32 _bullet_static_friction = 0.0f;
	f32 _bullet_dynamic_friction = 0.0f;
	f32 _bullet_restitution = 0.0f;

	void _solver_gui(lotus::physics::solvers::sequential_impulse::solver &solver) const {
		ImGui_SliderT<u32>("Num Velocity Iterations", &solver.num_velocity_iterations, 1, 100);
		ImGui_SliderT<u32>("Num Position Iterations", &solver.num_position_iterations, 0, 100);
		ImGui_SliderT<u32>("Num Substeps", &solver.num_substeps, 1, 100);
		ImGui_SliderT<scalar>("Baumgarte Stabilization", &solver.baumgarte_stabilization, 0.0f, 100.0f);
		ImGui_SliderT<scalar>("Position Iteration Coefficient", &solver.position_iteration_coefficient, 0.0f, 2.0f);
	}
	void _solver_gui(lotus::physics::solvers::avbd::solver &solver) const {
		ImGui_SliderT<u32>("Num Iterations", &solver.num_iterations, 1, 100);
		ImGui_SliderT<scalar>("Contact Damping", &solver.contact_damping, 0.0f, 1.0f);
		ImGui_SliderT<scalar>("Stiffness Ramping", &solver.stiffness_ramping, 1.0f, 1000.0f, "%.3f", ImGuiSliderFlags_Logarithmic);
		if (solver.has_indefinite_hessians) {
			ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "Indefinite Hessians");
			solver.has_indefinite_hessians = false;
		}
	}
	void _solver_gui(lotus::physics::solvers::xpbd::solver &solver) const {
		ImGui_SliderT<u32>("Num Iterations", &solver.num_iterations, 1, 100);
	}

	void _copy_settings_to(lotus::physics::solvers::sequential_impulse::solver &new_solver, const lotus::physics::solvers::sequential_impulse::solver &old_solver) const {
		new_solver.num_velocity_iterations = old_solver.num_velocity_iterations;
		new_solver.num_position_iterations = old_solver.num_position_iterations;
		new_solver.num_substeps = old_solver.num_substeps;
		new_solver.baumgarte_stabilization = old_solver.baumgarte_stabilization;
		new_solver.position_iteration_coefficient = old_solver.position_iteration_coefficient;
	}
	void _copy_settings_to(lotus::physics::solvers::avbd::solver &new_solver, const lotus::physics::solvers::avbd::solver &old_solver) const {
		new_solver.num_iterations = old_solver.num_iterations;
		new_solver.contact_damping = old_solver.contact_damping;
		new_solver.stiffness_ramping = old_solver.stiffness_ramping;
	}
	void _copy_settings_to(lotus::physics::solvers::xpbd::solver &new_solver, const lotus::physics::solvers::xpbd::solver &old_solver) const {
		new_solver.num_iterations = old_solver.num_iterations;
	}
};
