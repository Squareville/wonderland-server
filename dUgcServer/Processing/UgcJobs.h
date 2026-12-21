#pragma once
#include <filesystem>
#include "Cop2Process.h"
#include "UgcIconParams.h"
#include "UgcStorage.h"
#include "UgcKeys.h"

namespace UgcJobs {
	struct Settings {
		std::filesystem::path executable, client;
		Cop2Process::Budget budget;
		unsigned threads{2}, samples{64}, maxBricks{};
		uint64_t maxRays{};
		bool superEmissive{};
		bool quadrupeds{};
		bool bendPetKnees{};
		std::string backend{"cpu"};
		UgcRender::IconOptions icon;
		UgcIconParams::Values defaults;
	};

	struct ModularInput {
		std::vector<uint32_t> lots;
		int32_t buildType{};
		std::string key;
		UgcIconParams::Values iconValues;
	};

	struct Outcome {
		bool ok{};
		std::string error, note;
		UgcStorage::Files files;
		bool aoBaked{}, empty{};
		std::string stats, options;
	};

	void AddDownload(UgcStorage::Files&, const std::string& name, const std::string& data);
	std::string LxfmlFromBlob(const std::string& blob);
	size_t CountParts(std::string_view lxfml);
	uint64_t EstimateMemory(size_t parts, const Settings&);
	std::optional<std::string> WithIconTime(const std::string& stats, double iconMs, double& change);
	Outcome ProcessModel(const std::string& blob, const Settings&, uint64_t seed = 0, const UgcIconParams::Values& values = {});
	Outcome ProcessModular(const ModularInput&, const Settings&, bool assembly = false);
	Outcome Redraw(const std::string& nif, const Settings&, const UgcIconParams::Values&, uint64_t seed);
}
