// Tessera kernel: the protocol every engine speaks.
//
// An engine owns its core algorithms and a present() step that turns its
// state into neutral render packets. The kernel owns everything engines
// share: JSON, grid channels, records, render packets, device selection,
// file output and registration. Include the module headers you need, or
// this header for all of them.
#pragma once

#include "tessera/kernel/air.hpp"
#include "tessera/kernel/blocks.hpp"
#include "tessera/kernel/clip.hpp"
#include "tessera/kernel/cloud_field.hpp"
#include "tessera/kernel/context.hpp"
#include "tessera/kernel/crew.hpp"
#include "tessera/kernel/design.hpp"
#include "tessera/kernel/draught.hpp"
#include "tessera/kernel/engine.hpp"
#include "tessera/kernel/globe.hpp"
#include "tessera/kernel/gpu.hpp"
#include "tessera/kernel/grid.hpp"
#include "tessera/kernel/ground.hpp"
#include "tessera/kernel/gullies.hpp"
#include "tessera/kernel/gust.hpp"
#include "tessera/kernel/host.hpp"
#include "tessera/kernel/io.hpp"
#include "tessera/kernel/json.hpp"
#include "tessera/kernel/math.hpp"
#include "tessera/kernel/nav.hpp"
#include "tessera/kernel/noise.hpp"
#include "tessera/kernel/rays.hpp"
#include "tessera/kernel/scene.hpp"
#include "tessera/kernel/shape.hpp"
#include "tessera/kernel/sky.hpp"
#include "tessera/kernel/slump.hpp"
#include "tessera/kernel/solid.hpp"
#include "tessera/kernel/stage.hpp"
#include "tessera/kernel/water.hpp"
