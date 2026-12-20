#pragma once

#include <string>

#include "UgcJobs.h"

// Forward native part LOTs to COP2. The worker resolves assets against the effective client.
namespace UgcCdClient {
	bool GatherModular(const std::string& modules, UgcJobs::ModularInput& input, std::string& error);
}
