#include <cstdlib>
#include <iostream>
#include <memory>
#include <mutex>

#include "./integrator/ppm_apa.hpp"
#include "./render/camera.hpp"
#include "./render/config.hpp"
#include "./render/save_image.hpp"
#include "./render/scene.hpp"
#include "./render/sensor.hpp"

#include "./thread/pool.hpp"

int main( int argc, char* argv[] ) {
	Render::Config const config(
		400, // image width
		400, // image height
		1024, // samples per pixel // 2048
		5, // max path trace depth
		255 // Number of threads requested (will be clamped in Thread::Pool)
	);

	Render::Sensor sensor( config );

	// Cornell camera, coordinates for world up using the z axis
	Render::Camera const camera(
		Double3( -278, -800, 273 ), // Camera (lens) position
		Double3( -278, 0, 273 ), // camera look at (target)
		50., // Camera lens focal length, in mm
		config
	);

	Render::Scene const scene;
	if ( !scene.is_valid() ) {
		std::cout << "Nothing to render, no light and/or object(s)." << std::endl;
		return EXIT_FAILURE;
	}

	std::cout << "\033[32mRender start\033[0m" << std::endl; // Green text, such luxury. XD

	// Thread pool
	Thread::Pool thread_pool( config.max_threads );
	std::mutex lock;

	std::uint32_t const n_work_load = config.n_pixel_sample;
	std::uint32_t completed{ 0 };

	for ( std::uint32_t iteration{ 0 }; iteration < n_work_load; ++iteration ) {
		thread_pool.add_task( [&, iteration]
			{
				// Task code
				std::unique_ptr<Integrator::PPM_APA> p_integrator = std::make_unique<Integrator::PPM_APA>( camera, sensor, scene, config,
					160'000, // Global photons emitted
					scene.get_scene_radius() * 0.008, // Initial search radius, 0.8% of scene radius
					0.75 // Alpha, radius reduction (higher value -> slower reduction)
				);

				// Execute task
				p_integrator->process( iteration );

				// Print out progress
				{
					std::unique_lock<std::mutex> lock_guard( lock );
					++completed;
					std::ios current_state( nullptr );
					current_state.copyfmt( std::cout );

					std::float_t const percent = completed * 100.f / n_work_load;
					std::uint8_t const fill = static_cast<std::uint8_t>( std::floor( percent * 0.5f ) );

					std::cout
						<< "\rProgress ["
						<< std::string( fill, '=' ) << std::string( 50 - fill, ' ' )
						<< "]";

					std::cout.copyfmt( current_state );
					std::cout << std::flush;
				} // release lock
			} // end of task/lambda code
		); // end of .add_task
	}

	// Waits for all tasks to be completed
	thread_pool.wait();

	std::cout << std::endl;

	std::cout << "Saving image." << std::endl;
	if ( !Render::SaveImage( "result", sensor, config ) ) {
		std::cout << "PANIC! Could not save image." << std::endl;
		return EXIT_FAILURE;
	}

	std::cout << "Work complete." << std::endl;
	return EXIT_SUCCESS;
};
