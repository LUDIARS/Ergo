#pragma once
/// Ergo Studio's name for the Tela GPU layer, which moved to the companion module ergo_tela_layer
/// (spec/module/tela_layer.md) so that code outside the Studio (ergo_live_review_overlay) can use it without
/// the Studio's namespace.
#include "ergo/tela_layer/tela_layer.h"

namespace ergo::studio::tela_shell {

using TelaLayer = ::ergo::tela_layer::TelaLayer;

} // namespace ergo::studio::tela_shell
