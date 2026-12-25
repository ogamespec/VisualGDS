#pragma once

#include "clipper2/clipper.h"

#include <cstdint>

namespace gds {

// Converts a Clipper2 polygon tree (outer contours with child holes) into
// single-loop GDSII-compatible boundaries using zero-width keyhole cuts.
// The filled area is exactly outer minus holes. `gridStep` keeps the cut
// vertices on the layout grid (the size of one mask pixel); the cut then
// attaches at least one step outside the hole.
// Based on the keyholing sample published by Angus Johnson (Clipper2 author):
// https://github.com/AngusJohnson/Clipper2/discussions/820
bool keyholePolyTree(const Clipper2Lib::PolyTree64& tree, Clipper2Lib::Paths64& solution,
                     int64_t gridStep = 1);

} // namespace gds
