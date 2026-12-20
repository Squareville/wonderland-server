#include "UgcBricks.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <sstream>

#include "tinyxml2.h"
#include "ZCompression.h"

namespace {
	template<typename T>
	bool ReadAt(std::string_view data, size_t offset, T& value) {
		if (offset > data.size() || sizeof(T) > data.size() - offset) return false;
		std::memcpy(&value, data.data() + offset, sizeof(T));
		return true;
	}

	std::string Lower(std::string_view text) {
		std::string out(text);
		std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return out;
	}
}

namespace UgcBricks {
	std::map<uint32_t, Material> ParseMaterials(std::string_view xml) {
		std::map<uint32_t, Material> materials;
		tinyxml2::XMLDocument doc;
		if (doc.Parse(xml.data(), xml.size()) != tinyxml2::XML_SUCCESS) return materials;
		const auto* root = doc.FirstChildElement("Materials");
		if (!root) return materials;
		for (const auto* element = root->FirstChildElement("Material"); element; element = element->NextSiblingElement("Material")) {
			const auto id = element->UnsignedAttribute("MatID", 0);
			if (id == 0) continue;
			const auto channel = [element](const char* name, uint32_t fallback) {
				return static_cast<uint8_t>(std::min<uint32_t>(element->UnsignedAttribute(name, fallback), 255));
			};
			materials[id] = Material{ channel("Red", 160), channel("Green", 160), channel("Blue", 160), channel("Alpha", 255), element->Attribute("MaterialType") ? element->Attribute("MaterialType") : "" };
		}
		return materials;
	}

	std::optional<std::string> ReadZipEntry(std::string_view zip, std::string_view name) {
		// The end of central directory record is in the last 64 KiB + 22 bytes
		constexpr uint32_t END_SIGNATURE = 0x06054b50;
		constexpr uint32_t CENTRAL_SIGNATURE = 0x02014b50;
		constexpr uint32_t LOCAL_SIGNATURE = 0x04034b50;
		if (zip.size() < 22) return std::nullopt;
		size_t end = std::string_view::npos;
		const size_t lowest = zip.size() > 22 + 65535 ? zip.size() - 22 - 65535 : 0;
		for (size_t i = zip.size() - 22 + 1; i-- > lowest;) {
			uint32_t signature{};
			if (ReadAt(zip, i, signature) && signature == END_SIGNATURE) {
				end = i;
				break;
			}
		}
		if (end == std::string_view::npos) return std::nullopt;
		uint16_t entries{};
		uint32_t directoryOffset{};
		if (!ReadAt(zip, end + 10, entries) || !ReadAt(zip, end + 16, directoryOffset)) return std::nullopt;

		const auto wanted = Lower(name);
		size_t offset = directoryOffset;
		for (uint16_t i = 0; i < entries; i++) {
			uint32_t signature{}, compressedSize{}, size{}, localOffset{};
			uint16_t method{}, nameLength{}, extraLength{}, commentLength{};
			if (!ReadAt(zip, offset, signature) || signature != CENTRAL_SIGNATURE || !ReadAt(zip, offset + 10, method) ||
				!ReadAt(zip, offset + 20, compressedSize) || !ReadAt(zip, offset + 24, size) || !ReadAt(zip, offset + 28, nameLength) ||
				!ReadAt(zip, offset + 30, extraLength) || !ReadAt(zip, offset + 32, commentLength) || !ReadAt(zip, offset + 42, localOffset) ||
				offset + 46 + nameLength > zip.size()) {
				return std::nullopt;
			}
			const auto entryName = zip.substr(offset + 46, nameLength);
			offset += 46 + nameLength + extraLength + commentLength;
			if (Lower(entryName) != wanted) continue;

			uint16_t localNameLength{}, localExtraLength{};
			if (!ReadAt(zip, localOffset, signature) || signature != LOCAL_SIGNATURE || !ReadAt(zip, localOffset + 26, localNameLength) ||
				!ReadAt(zip, localOffset + 28, localExtraLength)) {
				return std::nullopt;
			}
			const size_t dataStart = static_cast<size_t>(localOffset) + 30 + localNameLength + localExtraLength;
			if (dataStart > zip.size() || compressedSize > zip.size() - dataStart) return std::nullopt;
			const auto data = zip.substr(dataStart, compressedSize);
			if (method == 0) return std::string(data);
			if (method == 8) return ZCompression::InflateRaw(data, size);
			return std::nullopt;
		}
		return std::nullopt;
	}

	std::optional<std::string> ReadFile(const std::filesystem::path& path) {
		std::ifstream file(path, std::ios::binary);
		if (!file) return std::nullopt;
		std::ostringstream contents;
		contents << file.rdbuf();
		return contents.str();
	}
}
