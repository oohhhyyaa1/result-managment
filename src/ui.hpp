// Terminal user interface built on FTXUI.
#pragma once

#include <functional>

#include "core.hpp"
#include "ftxui/component/component_base.hpp"

namespace srms {

// Builds the whole application as one component. `quit` is called when the
// user chooses to leave. `store` and `accounts` must outlive the component.
ftxui::Component makeApp(Store& store, Accounts& accounts,
                         std::function<void()> quit);

}  // namespace srms
