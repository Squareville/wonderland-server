#pragma once
#include <string>
#include <string_view>
#include <cstdint>
namespace UgcFormats {
	std::string Md5Hex(std::string_view data);
	std::string ChecksumXml(std::string_view data);
	bool ReadChecksumXml(std::string_view xml, std::string& md5, uint32_t& size);
}
