// Statue of Liberty geometry (see liberty.cpp): pedestal on the star fort, and the sculpted copper figure.
#pragma once
#include "geometry.h"

namespace nl {
/// fort and granite pedestal centred on C (ground level); returns the height of the pedestal top
float buildLibertyPedestal(vec3 C, MeshBuilder& stone, MeshBuilder& granite, MeshBuilder& dark);
/// the figure standing at C (C.y = the pedestal top), facing +z: copper, gold flame, dark crown windows
void buildLibertyFigure(vec3 C, MeshBuilder& copper, MeshBuilder& flame, MeshBuilder& dark);
}  // namespace nl
