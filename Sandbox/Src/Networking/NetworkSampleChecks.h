#pragma once
#include "Includes/CppIncludes.h"

// scripted checks of the networking sample: several headless machines in one process on loopback sockets
// runs those whose name contains the filter, prints PASS or FAIL for each, returns 0 if all passed
int RunNetworkSampleChecks(const std::string& filter, const std::function<void(std::string_view)>& print);
