#pragma once
// A game's box in 3D, drawn by Metal (box.mm).
#include "../../linux/impeller/kernel.hpp"
#include "../../ui/box3d_model.hpp"

#include <array>
#include <memory>

namespace lm_impeller {
// `faces`: its front, back and spine, printed; `version` changes when they do. Null without a GPU.
std::shared_ptr<Image> drawBox(const box3d::Pose& pose, const std::array<std::shared_ptr<Image>, 3>& faces, uint64_t version);
void boxReset();
}
