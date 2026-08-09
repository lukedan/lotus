#include "lotus/physics/world.h"

/// \file
/// Implementation of the physics world.

#include "lotus/logging.h"
#include "lotus/utils/profiler.h"
#include "lotus/utils/job_system.h"
#include "lotus/collision/algorithms/contact_manifold.h"
#include "lotus/collision/contact.h"

namespace lotus::physics {
	void world::overlap_data::update_contact() {
		body *body1 = &bodies.first->this_body;
		body *body2 = &bodies.second->this_body;
		if (body1->body_shape->get_type() > body2->body_shape->get_type()) {
			std::swap(body1, body2);
		}
		const std::optional<collision::contact_manifold> col = collision::contact::detect(
			*body1->body_shape, body1->state.position, *body2->body_shape, body2->state.position
		);
		if (col && !col->points.empty()) {
			constraints::rigid_body_contact &constraint = contact.emplace();
			constraint.body1 = body1;
			constraint.body2 = body2;
			constraint.tangents = tangent_frame<scalar>::from_normal(col->normal);
			for (const collision::contact_manifold::point &manifold_pt : col->points) {
				constraints::rigid_body_contact::point &pt = constraint.contact_points.emplace_back();
				pt.local_position1 = manifold_pt.local_position1;
				pt.local_position2 = manifold_pt.local_position2;
			}
		} else {
			contact.reset();
		}
	}


	void world::update_contact_constraints(job_system::manager &job_man) {
		profiler::scope p1;

		++_timestamp;

		// collect pairs of bodies that have collision disabled explicitly
		std::vector<std::pair<body*, body*>> collision_disabled;
		{
			for (const constraints::spring &spring : springs) {
				if (spring.disable_collision && spring.body1 && spring.body2) {
					collision_disabled.emplace_back(std::minmax(spring.body1, spring.body2));
				}
			}
			for (const constraints::pin &pin : pins) {
				if (pin.disable_collision && pin.body1 && pin.body2) {
					collision_disabled.emplace_back(std::minmax(pin.body1, pin.body2));
				}
			}
			for (const constraints::hinge &hinge : hinges) {
				if (hinge.disable_collision && hinge.body1 && hinge.body2) {
					collision_disabled.emplace_back(std::minmax(hinge.body1, hinge.body2));
				}
			}
			std::ranges::sort(collision_disabled);
			const auto to_erase = std::ranges::unique(collision_disabled);
			collision_disabled.erase(to_erase.begin(), to_erase.end());
		}
		const auto is_collision_disabled = [&](body_data *lhs, body_data *rhs) {
			const std::pair<body*, body*> bodies = std::minmax(&lhs->this_body, &rhs->this_body);
			auto it = std::ranges::lower_bound(collision_disabled, bodies);
			return it != collision_disabled.end() && *it == bodies;
		};

		std::ranges::stable_sort(_bodies_to_update, [](const _body_aabb_update &lhs, const _body_aabb_update &rhs) {
			return lhs.target->unique_id < rhs.target->unique_id;
		});
		{
			const auto to_erase = std::ranges::unique(
				_bodies_to_update, [](const _body_aabb_update &lhs, const _body_aabb_update &rhs) {
					return lhs.target == rhs.target;
				}
			);
			_bodies_to_update.erase(to_erase.begin(), to_erase.end());
		}

		std::vector<_body_aabb_update> bodies_to_update;
		std::vector<_body_aabb_update> bodies_to_add;
		for (_body_aabb_update update : _bodies_to_update) {
			// filter out NaNs
			if (update.new_aabb.min.has_nan() || update.new_aabb.max.has_nan()) {
				update.new_aabb = aab3s::create_infinity().negated();
			}
			if (update.target->node->get_parent()) {
				bodies_to_update.emplace_back(update);
			} else {
				bodies_to_add.emplace_back(update);
			}
		}
		_bodies_to_update.clear();

		std::vector<body_data_pair> add_contacts;
		std::vector<body_data_pair> remove_contacts;
		{
			profiler::scope p2(u8"Update AABBs");

			// update each body, recording removed and added overlaps
			for (const _body_aabb_update &cur : bodies_to_update) {
				{
					profiler::scope p3(u8"Dual Query");
					_body_bvh.query_dual_aab(
						cur.target->aabb, cur.new_aabb,
						[&](const body_bvh::leaf_node *other) {
							if (cur.target != other->value) {
								remove_contacts.emplace_back(cur.target, other->value);
							}
						}, [&](const body_bvh::leaf_node *other) {
							if (cur.target != other->value && !is_collision_disabled(cur.target, other->value)) {
								add_contacts.emplace_back(cur.target, other->value);
							}
						}, [](const body_bvh::leaf_node*) {
							// do nothing if the overlap is still there
						}
					);
				}

				{
					profiler::scope p3(u8"Update");
					cur.target->set_aabb(cur.new_aabb, _timestamp);
					if constexpr (use_bvh_updates) {
						_body_bvh.update(cur.target->node, cur.new_aabb);
					} else {
						_body_bvh.detach(cur.target->node);
						_body_bvh.insert(cur.target->node, cur.new_aabb);
					}
					_maybe_validate_bvh();
				}
			}

			{ // insert new bodies
				profiler::scope p3(u8"Insert Bodies");
				for (const _body_aabb_update &add : bodies_to_add) {
					add.target->aabb = add.new_aabb;
					_body_bvh.query_aab(add.new_aabb, [&](const body_bvh::leaf_node *other) {
						if (is_collision_disabled(add.target, other->value)) {
							return;
						}
						add_contacts.emplace_back(body_data_pair(add.target, other->value));
					});
					_body_bvh.insert(add.target->node, add.new_aabb);
				}
			}
		}

		std::vector<overlap_data> new_overlaps;
		{ // process removed and added overlaps by three-way "merging" them with the current list of overlaps
			profiler::scope p3(u8"Update Overlaps");
			std::ranges::sort(add_contacts);
			std::ranges::sort(remove_contacts);
			std::vector<overlap_data> old_overlaps = std::exchange(_overlaps, {});
			new_overlaps.reserve(old_overlaps.size() + add_contacts.size());
			auto add_it = add_contacts.begin();
			auto remove_it = remove_contacts.begin();
			auto overlap_it = old_overlaps.begin();
			while (
				add_it != add_contacts.end() ||
				remove_it != remove_contacts.end() ||
				overlap_it != old_overlaps.end()
			) {
				// disregard overlaps that are both added and removed - its status hasn't changed
				const auto skip_new_item = [&]() {
					return
						add_it != add_contacts.end() &&
						remove_it != remove_contacts.end() &&
						*add_it == *remove_it;
				};
				if (skip_new_item()) {
					do {
						++add_it;
						++remove_it;
					} while (skip_new_item());
					continue;
				}
				// check if we take from the add queue
				if (
					add_it != add_contacts.end() &&
					(remove_it == remove_contacts.end() || *add_it < *remove_it) &&
					(overlap_it == old_overlaps.end() || *add_it < overlap_it->bodies)
				) {
					new_overlaps.emplace_back(*add_it);
					++add_it;
					continue;
				}
				// the remove list can contain pairs with collision disabled; skip over them
				if (
					overlap_it != old_overlaps.end() &&
					remove_it != remove_contacts.end() &&
					*remove_it < overlap_it->bodies
				) {
					crash_if(!is_collision_disabled(remove_it->first, remove_it->second));
					++remove_it;
					continue;
				}
				// otherwise, process an old overlap
				crash_if(overlap_it == old_overlaps.end());
				if (remove_it == remove_contacts.end() || *remove_it != overlap_it->bodies) {
					// take from the old queue
					new_overlaps.emplace_back(std::move(*overlap_it));
				} else { // this overlap is erased - ignore
					++remove_it;
				}
				++overlap_it;
			}
		}

		{ // finally, update all existing contacts
			if (multithreaded) {
				const auto num_overlaps = static_cast<u32>(new_overlaps.size());
				job_system::resource_handle input_overlaps =
					job_man.create_resource_with_value<std::vector<overlap_data>>(std::move(new_overlaps));
				job_system::resource_handle output_overlaps = job_man.create_resource<std::vector<overlap_data>>();
				job_man.schedule_multi_job(
					+[](u32, overlap_data input) -> std::tuple<overlap_data> {
						profiler::scope p1(u8"Update Overlap");
						input.update_contact();
						return { input };
					},
					{ input_overlaps }, { output_overlaps }, num_overlaps
				);
				_overlaps = job_man.get_resource_value_blocking<std::vector<overlap_data>>(output_overlaps);
			} else {
				for (overlap_data &overlap : new_overlaps) {
					overlap.update_contact();
				}
				_overlaps = std::move(new_overlaps);
			}
		}
	}

	void world::on_body_moved(body_data *bdata) {
		const aab3s tight_aab =
			bdata->this_body.body_shape->get_aabb_with_transform(bdata->this_body.state.position);
		if (!bdata->aabb.contains(tight_aab)) {
			_bodies_to_update.emplace_back(
				bdata, _get_expanded_aab(tight_aab, bdata->this_body.state.velocity.linear)
			);
		}
	}

	void world::_maybe_validate_bvh() const {
		if constexpr (validate_bvh) {
			_body_bvh.validate([](const body_bvh::node *n, const char8_t *msg) {
				log().error("Node {:x}: {}", reinterpret_cast<intptr_t>(n), reinterpret_cast<const char*>(msg));
				pause_for_debugger();
			});
		}
	}
}
