#pragma once

// LerpKit Declarative & Reactive C++23 UI Umbrella Header.
//
// Include this single header for:
//   - Fine-grained reactive graph: State<T>, Computed<T>, computed(), effect(),
//     untrack(), BatchScope, Binding<T>, State::field / map, SignalOf, WritableSignalOf
//   - Core declarative builders: ui::VStack, ui::HStack, ui::ZStack, ui::GlassBox,
//     ui::Grid, ui::Text / ui::Label, ui::Btn / ui::Button, ui::Toggle / ui::Switch,
//     ui::Input / ui::TextField, ui::Slider, ui::Icon, ui::Show, ui::ForEach, ui::Anim
//   - All 38 desktop widget builders: ui::PreferencesPage, ui::PreferencesGroup,
//     ui::SwitchRow, ui::Sidebar, ui::OverlaySplitView, ui::HeaderBar, ui::Card, etc.
//
// Convention: keep `ui::` qualified (e.g. `using namespace lerp::kit; ui::SwitchRow()...`)
// so builder names (`ui::SwitchRow`) and item pointers (`SwitchRow*`) never collide.

#include "lerp/kit/Declarative.hpp"
#include "lerp/kit/DeclarativeWidgets.hpp"
#include "lerp/kit/Reactive.hpp"
