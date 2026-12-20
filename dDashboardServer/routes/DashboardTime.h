#pragma once
#include <chrono>
#include <filesystem>

namespace DashboardTime {
	inline auto ToSystem(std::filesystem::file_time_type time) {
#ifdef _MSC_VER
		return std::chrono::clock_cast<std::chrono::system_clock>(time);
#else
		return std::filesystem::file_time_type::clock::to_sys(time);
#endif
	}
	inline auto FromSystem(std::chrono::system_clock::time_point time) {
#ifdef _MSC_VER
		return std::chrono::clock_cast<std::filesystem::file_time_type::clock>(time);
#else
		return std::filesystem::file_time_type::clock::from_sys(time);
#endif
	}
}
