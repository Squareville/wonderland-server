#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>

// Dashboard material lookup and artifact reads. COP2 owns all geometry.
namespace UgcBricks {
	// An LDD material: sRGB color and opacity, 0-255, and its MaterialType (shinyPlastic, shinySteel, glitter, ...)
	struct Material {
		uint8_t r{ 160 };
		uint8_t g{ 160 };
		uint8_t b{ 160 };
		uint8_t a{ 255 };
		std::string type;
		bool Transparent() const { return a < 255; }
	};

	// Materials.xml: MatID -> color and type
	std::map<uint32_t, Material> ParseMaterials(std::string_view xml);

	// A file from a zip archive (stored or deflated), matched without regard to case; nullopt when it isn't there
	std::optional<std::string> ReadZipEntry(std::string_view zip, std::string_view name);

	// Reads a whole file; nullopt when it can't
	std::optional<std::string> ReadFile(const std::filesystem::path& path);
}
