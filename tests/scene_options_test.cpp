// Procedural control validation. GPL-3.0.
#include "../src/liveshell_scene_options.hpp"
#include <cassert>
#include <cstdio>
int main() {
	int n = -1;
	using liveshell_scene::query_integer;
	assert(query_integer("s=200&m=3", "m", 0, 3, n) && n == 3);
	assert(query_integer("m=0&s=25", "s", 25, 200, n) && n == 25);
	assert(query_integer("m=0&s=200", "s", 25, 200, n) && n == 200);
	for (const char* bad : {"", "m=", "m=-1", "m=4", "m=1foo", "xm=1", "m=1&m=2", "m=99999999999999999999999999999", "m=%31", "m=+1"}) {
		n = -1;
		assert(!query_integer(bad, "m", 0, 3, n) && n == -1);
	}
	assert(!query_integer("s=24", "s", 25, 200, n));
	assert(!query_integer("s=201", "s", 25, 200, n));
	std::puts("All procedural control validation checks passed.");
}
