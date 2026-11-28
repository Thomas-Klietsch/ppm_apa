#pragma once

#include "../mathematics/double3.hpp"

// Generate an Euler coordinate system, from a vector.
// The tangent plane is defined for a sphere around the Z axis,
// making the tangent vector turning (right) around the Z axis,
// and bi-tangent vector pointing up.
class Orthogonal final {

private:

	Double3 x_axis{ Double3::X }; // Tangent
	Double3 y_axis{ Double3::Y }; // Bi-tangent
	Double3 z_axis{ Double3::Z }; // Normal to tangent plane

public:

	Orthogonal() {};

	Orthogonal(
		Double3 const& vector
	) {
		// Define orthogonal space, using vector given as notmal (z axis)
		z_axis = vector.normalise();
		// Cross product will fail if the vector (z_axis) and world up (0,0,1) is colinear.
		Double3 const tmp = ( std::abs( z_axis.z ) > 0.99995 ) ? Double3::Y : Double3::Z;
		// Define tangent plane
		y_axis = ( z_axis.cross( tmp ) ).normalise(); // Right hand
		x_axis = y_axis.cross( z_axis ); // y and z are normalised and perpendicular, so x is length 1 by default
	};

	Double3 to_world(
		Double3 const& value
	) const {
		return x_axis * value.x + y_axis * value.y + z_axis * value.z;
	};

	Double3 to_local(
		Double3 const& value
	) const {
		return { x_axis.dot( value ), y_axis.dot( value ), z_axis.dot( value ) };
	};

	// Tangent plane vector (x axis, u texture)
	Double3 const& tangent() const { return x_axis; }
	// Tangent plane vector (y axis, v texture)
	Double3 const& bitangent() const { return y_axis; }
	// Normal vector to tangent plane (z axis)
	Double3 const& normal() const { return z_axis; }
};
