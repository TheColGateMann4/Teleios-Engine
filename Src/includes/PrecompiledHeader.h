#pragma once
// compiled once for each project and included into all of its files by TeleiosEngine.Precompiled.props.
// Only headers which hardly ever change belong here, each change compiles everything again.
// Files still include what they use: the example and other applications build without this header
#include "Includes/CppIncludes.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <deque>
#include <format>
#include <fstream>
#include <limits>
#include <mutex>
#include <set>
#include <string_view>
#include <thread>
#include <unordered_set>

#include <d3d12.h> // agility sdk
#include <DirectXMath.h>
#include <dxgi1_6.h>
#include "Includes/WRLNoWarnings.h"

// only to compile it once, Ecs/Registry.h is still the only place that uses EnTT
#include <entt/entity/registry.hpp>
