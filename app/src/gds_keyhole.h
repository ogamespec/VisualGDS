#pragma once

#include "clipper2/clipper.h"

namespace gds {

// Converts a Clipper2 polygon tree (outer contours with child holes) into
// single-loop GDSII-compatible boundaries using zero-width keyhole cuts.
// Based on the keyholing sample published by Angus Johnson (Clipper2 author):
// https://github.com/AngusJohnson/Clipper2/discussions/820
bool keyholePolyTree(const Clipper2Lib::PolyTree64& tree, Clipper2Lib::Paths64& solution);

} // namespace gds
