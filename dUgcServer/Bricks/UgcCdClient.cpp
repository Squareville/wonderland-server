#include "UgcCdClient.h"
#include "UgcKeys.h"

namespace UgcCdClient {
	bool GatherModular(const std::string& modules, UgcJobs::ModularInput& input, std::string& error) {
		input.lots = UgcModularKey::Lots(modules);
		// COP2 validates build type, slots and assembly against the effective client.
		if (input.lots.size() != 3 && input.lots.size() != 7) {
			error = "Expected three rocket or seven car parts";
			return false;
		}
		input.buildType = input.lots.size() == 3 ? 3 : 6;
		input.key = UgcModularKey::Normalize(modules);
		return true;
	}
}
