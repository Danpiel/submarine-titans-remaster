#pragma once
#include <cstdint>
#include <vector>
#include <Windows.h>

// A file with high resolution versions of the pictures of the game, which are recognised by the hash of the original.
// The file is larger than what a 32 bit program likes to map, only the pictures that are needed are read.
class HdPack {
public:
#pragma pack(push, 1)
	struct Entry {
		uint64_t Hash; // Of the original
		uint32_t OriginalSize;
		uint16_t Width; // Of the original, the replacement is GetScale() times as large
		uint16_t Height;
		uint32_t Offset; // From the start of the file
		uint32_t Size;
	};
#pragma pack(pop)

	HdPack();
	~HdPack();

	bool Open(const wchar_t* path);
	bool Read(const Entry& entry, std::vector<uint8_t>* data);

	int32_t GetScale() const { return Scale; }
	std::vector<Entry> Entries;

	static uint64_t Hash(const uint8_t* data, size_t size);

private:
	HANDLE File;
	int32_t Scale;
};
