#pragma once

namespace ImportTable {
	// Makes the game call the replacement in place of a function that it imports by name
	bool Replace(const char* library, const char* name, void* replacement);
}
