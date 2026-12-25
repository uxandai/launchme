#pragma once
// A game's box in 3D, drawn by Metal (box.mm).
#include "../../linux/impeller/kernel.hpp"
#include "../../ui/box3d_model.hpp"

#include <array>
#include <memory>

namespace lm_impeller {
// `faces`: its front, back and spine, printed; `version` changes when they do. Null without a GPU.
// `slot`: whose shape, prints and last picture are kept: 0 the box, 1 what lies beside it.
inline constexpr int box_slots = 2;
std::shared_ptr<Image> drawBox(const box3d::Pose& pose, const std::array<std::shared_ptr<Image>, 3>& faces, uint64_t version, int slot = 0);
void boxReset();
}
