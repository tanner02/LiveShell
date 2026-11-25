// Strict parsing for the procedural scene controls. GPL-3.0.
#pragma once
#include <string>

namespace liveshell_scene {
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
constexpr int maximum_mode = 5;
#else
constexpr int maximum_mode = 4;
#endif
inline bool query_integer(const std::string& query, const std::string& key, int minimum, int maximum, int& out) {
	bool found = false;
	int value = 0;
	for (size_t start = 0; start < query.size();) {
		const size_t end = query.find('&', start);
		const std::string field = query.substr(start, end == std::string::npos ? end : end - start);
		if (field.compare(0, key.size() + 1, key + "=") == 0) {
			if (found || field.size() == key.size() + 1) return false;
			found = true;
			for (size_t i = key.size() + 1; i < field.size(); ++i) {
				if (field[i] < '0' || field[i] > '9') return false;
				const int digit = field[i] - '0';
				if (value > maximum / 10 || (value == maximum / 10 && digit > maximum % 10)) return false;
				value = value * 10 + digit;
			}
		}
		if (end == std::string::npos) break;
		start = end + 1;
	}
	if (!found || value < minimum) return false;
	out = value;
	return true;
}
} // namespace liveshell_scene
