#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Cop2Process {
	struct Budget {
		unsigned timeoutSeconds = 300;
		uint64_t memoryBytes = 0;
		unsigned cpuPercent = 0; // Share of the machine per running worker on Windows
	};
	// Absolute executable and arguments. No shell, no changes to the server's working directory.
	void Run(const std::filesystem::path& executable, const std::vector<std::string>& args, const Budget& budget);
}
