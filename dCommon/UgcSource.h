#pragma once
#include "Sd0.h"

// Preserve stored bytes. The wire packet requires SD0 even for a legacy raw XML row.
namespace UgcSource {
	inline std::string Xml(const std::string& blob) {
		std::string_view plain(blob);
		if (plain.starts_with("\xEF\xBB\xBF")) plain.remove_prefix(3);
		const auto start = plain.find_first_not_of(" \t\r\n");
		if (start != plain.npos && plain[start] == '<') return blob;
		if (plain.size() < 5 || (!plain.starts_with("sd0") && plain.front() != char(0x78))) return {};
		std::stringstream stream(blob);
		try {
			Sd0 sd0(stream);
			return sd0.GetAsStringUncompressed();
		} catch (...) {
			return {};
		}
	}

	inline std::string Packet(std::string stored) {
		if (stored.starts_with(Sd0::SD0_HEADER)) return stored;
		const auto xml = Xml(stored);
		return xml.empty() ? std::string() : Sd0::Compress(xml);
	}
}
