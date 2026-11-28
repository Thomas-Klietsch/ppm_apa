// Copyright (c) 2026 Thomas Klietsch, all rights reserved.
//
// Licensed under the GNU Lesser General Public License, version 3.0 or later
//
// This program is free software: you can redistribute it and/or
// modify it under the terms of the GNU Lesser General Public License
// as published by the Free Software Foundation, either version 3 of
// the License, or ( at your option ) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.See the
// GNU Lesser General Public License for more details.
//
// You should have received a copy of the GNU Lesser General
// Public License along with this program.If not, see < https://www.gnu.org/licenses/>.

#pragma once

#include <cstdint>

#include "../bxdf/shading_correction.hpp"
#include "../integrator/kd-tree.hpp"
#include "../integrator/photon.hpp"
#include "../mathematics/constant.hpp"
#include "../render/camera.hpp"
#include "../render/config.hpp"
#include "../render/scene.hpp"
#include "../render/sensor.hpp"

// Claude Knaus and Matthias Zwicker
// Progressive Photon Mapping: A Probabilistic Approach (2011)

namespace Integrator {

	class PPM_APA final {

	private:

		// Number of surface bounces, from emitter(s) and camera
		std::uint8_t const max_path_length;

		Render::Camera const camera;
		Render::Scene const scene;
		Render::Sensor& sensor;

		Random::Mersenne prng;

		// Number of photons to emit
		std::uint32_t const n_global_sample;

		// Traced photons
		std::vector<Integrator::Photon> global_photon;

		// k-d trees
		Integrator::KDTree global_kdtree;

		// PPM
		std::double_t const initial_radius;
		std::double_t const alpha{ 0.7 };

		// Calculated in process()
		std::float_t gather_radius{ 0 };

	public:

		PPM_APA() = delete;

		PPM_APA(
			Render::Camera const& camera,
			Render::Sensor& sensor,
			Render::Scene const& scene,
			Render::Config const& config,
			// Number of global photons emitted
			std::uint32_t const n_global_sample,
			std::double_t const initial_radius,
			std::double_t const alpha = 0.7
		)
			: camera( camera )
			, sensor( sensor )
			, scene( scene )
			, max_path_length( config.max_path_length )
			, n_global_sample( n_global_sample )
			, initial_radius( std::abs( initial_radius ) )
			, alpha( std::clamp( alpha, 0.001, 1. ) ) {

			// Reserve memory
			global_photon.reserve( config.max_path_length * n_global_sample );
		};

		void process(
			std::uint32_t const iteration
		) {
			// Equation 15 from the paper "Progressive Photon Mapping: A Probabilistic Approach"
			gather_radius = initial_radius * initial_radius;
			for ( std::uint32_t i{ 0 }; i < iteration; ++i )
				gather_radius *= ( i + alpha ) / ( i + 1 );
			gather_radius = std::sqrt( gather_radius );

			prng = Random::Mersenne( iteration * 0xc0c0 + 007 );

			// Clear storage
			global_photon.clear();

			// Trace global photons
			for ( std::uint32_t sample{ 0 }; sample < n_global_sample; ++sample )
				TraceEmission();

			// Build global photon maps
			if ( global_photon.size() )
				global_kdtree.build( global_photon );

			auto const [image_width, image_height] = camera.image_size();

			// Trace camera
			for ( std::uint16_t y{ 0 }; y < image_height; ++y )
				for ( std::uint16_t x{ 0 }; x < image_width; ++x )
					sensor.add_pixel( x, y, TraceCamera( x, y ) );
		};

	private:

		void TraceEmission() {
			std::uint32_t const emitter_id = scene.random_emitter( prng );
			auto const [p_emitter, emitter_select_probability]
				= scene.emitter( emitter_id );

			auto const [emitter_factor, emitter_point, emitter_direction, emitter_pdf_W, emitter_pdf_A]
				= p_emitter->emit( prng );

			Colour throughput = emitter_factor / ( emitter_select_probability * emitter_pdf_W * emitter_pdf_A );

			Ray::Section ray( emitter_point, emitter_direction, EPSILON_RAY );
			std::uint8_t depth{ 1 };

			while ( 1 ) {
				auto [f_hit, hit_distance, idata] = scene.intersect( ray );
				if ( !f_hit )
					return;

				std::shared_ptr<BxDF::Polymorphic> const& p_material = scene.material( idata.material_id );
				auto [bxdf_colour, bxdf_direction, bxdf_event, bxdf_pdf_W, bxdf_cos_theta]
					= p_material->sample( idata, BxDF::TraceMode::Importance, prng );

				switch ( bxdf_event ) {
					default:
					case BxDF::Event::None:
					case BxDF::Event::Emission: {
						return;
					}
					case BxDF::Event::Diffuse: {
						// Store photon
						global_photon.emplace_back( Photon{ idata.point, idata.from_direction, throughput } );

						// Update path trace
						throughput *= bxdf_colour * ( ( bxdf_cos_theta / bxdf_pdf_W ) * ShadingCorrection( bxdf_direction, idata.from_direction, idata, BxDF::TraceMode::Importance ) );
						break;
					}
					case BxDF::Event::Reflect:
					case BxDF::Event::Transmit: {
						throughput *= bxdf_colour * ShadingCorrection( bxdf_direction, idata.from_direction, idata, BxDF::TraceMode::Importance );
						break;
					}
				} // end switch

				if ( ++depth > max_path_length || throughput.is_black() )
					break;

				ray = Ray::Section( idata.point, bxdf_direction, EPSILON_RAY );
			} // end trace loop

			return;
		};

		Colour TraceCamera(
			std::uint16_t const x,
			std::uint16_t const y
		) {
			Ray::Section ray = camera.generate_ray( x, y, prng );

			std::uint8_t depth{ 1 };

			Colour throughput{ Colour::White }; // Affected by each material on the traced path
			Colour accumulate( Colour::Black ); // Sum of all photon maps and NEE contributions

			// Random emitter, and random point on it
			std::uint32_t const emitter_id = scene.random_emitter( prng );
			auto const [p_emitter, emitter_select_probability]
				= scene.emitter( emitter_id );
			auto const emitter_point = p_emitter->sample( prng );

			bool f_previous_dirac{ false }; // Dirac state of previous intersection material
			bool f_dirac_path{ true }; // Whether or not the whole path is dirac materials

			// Trace loop
			while ( 1 ) {
				auto const [f_hit, hit_distance, idata] = scene.intersect( ray );
				if ( !f_hit )
					return accumulate;

				std::shared_ptr<BxDF::Polymorphic> const& p_material = scene.material( idata.material_id );
				auto const [bxdf_colour, bxdf_direction, bxdf_event, bxdf_pdf_W, bxdf_cos_theta]
					= p_material->sample( idata, BxDF::TraceMode::Radiance, prng );

				switch ( bxdf_event ) {
					default:
					case BxDF::Event::None: {
						return accumulate;
					}
					case BxDF::Event::Emission: {
						if ( depth == 1 || f_dirac_path || f_previous_dirac ) {
							// Evaluate:
							//   direct hit on emitter from camera (no material or NEE has been done)
							//   a complete dirac path (no NEE)
							//   previous surface was dirac (e.g. no NEE)
							// Otherwise pixel is oversampled with NEE on diffuse surfaces
							auto const [p_emitter_hit, select_prb] = scene.emitter( p_material->emitter_id() );
							Colour const emission = p_emitter_hit->radiance( idata.point, -ray.direction );
							return accumulate + throughput * emission;
						}
						return accumulate;
					}
					case BxDF::Event::Diffuse: {
						// PPM_APA: Gather photons within radius
						auto const photon_id = global_kdtree.range_query( idata.point, gather_radius );
						std::uint32_t const count = photon_id.size();
						if ( count ) {
							Colour sum{ Colour::Black };
							for ( std::uint32_t i{ 0 }; i < count; ++i ) {
								Photon const& particle = global_photon[photon_id[i]];
								auto const [eval_factor, eval_pdf_W, eval_cos_theta]
									= p_material->evaluate( -ray.direction, particle.in_ray_dir, idata, BxDF::TraceMode::Radiance );
								sum += particle.energy * eval_factor;
							}
							accumulate += throughput * sum / ( pi * gather_radius * gather_radius * n_global_sample );
						}

						// PM: Low importance, gather k nearest photons
						// auto const [photon_id, largest_radius2] = global_kdtree.knn_query( idata.point, 8 );
						// std::uint32_t const count = photon_id.size();
						// if ( count ) {
						// 	Colour sum{ Colour::Black };
						// 	for ( std::uint32_t i{ 0 }; i < count; ++i ) {
						// 		Photon const& particle = global_photon[photon_id[i]];
						// 		auto const [eval_factor, eval_pdf_W, eval_cos_theta]
						// 			= p_material->evaluate( -ray.direction, particle.in_ray_dir, idata, BxDF::TraceMode::Radiance );
						// 		sum += particle.energy * eval_factor;
						// 	}
						// 	accumulate += throughput * sum / ( pi * largest_radius2 * n_global_sample );
						// }

						// Photon mapping only use first diffuse surface
						return accumulate;
					}
					case BxDF::Event::Reflect:
					case BxDF::Event::Transmit: {
						f_previous_dirac = true;
						throughput *= bxdf_colour;
						break;
					}
				} // end switch

				if ( ++depth > max_path_length || throughput.is_black() )
					return accumulate;

				ray = Ray::Section( idata.point, bxdf_direction, EPSILON_RAY );
			} // end trace loop
		};

	}; // end class
};
