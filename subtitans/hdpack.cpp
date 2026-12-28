#include "subtitans.h"
#include "hdpack.h"

HdPack::HdPack()
	: File(INVALID_HANDLE_VALUE)
	, Scale(0)
{
}

HdPack::~HdPack()
{
	if (File != INVALID_HANDLE_VALUE)
		CloseHandle(File);
}

static bool ReadExactly(HANDLE file, void* data, size_t size)
{
	DWORD count = 0;
	return ReadFile(file, data, (DWORD)size, &count, nullptr) && count == size;
}

bool HdPack::Open(const wchar_t* path)
{
	File = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (File == INVALID_HANDLE_VALUE)
		return false;

	struct {
		char Magic[4]; // STHD
		uint32_t Version;
		uint32_t Count;
	} header;

	const DWORD fileSize = GetFileSize(File, nullptr);
	if (fileSize == INVALID_FILE_SIZE || !ReadExactly(File, &header, sizeof(header)) || memcmp(header.Magic, "STHD", 4) != 0 || header.Version < 1 || header.Version > 2)
		return false;

	// The first version always had pictures of twice the size
	uint32_t scale = 2;
	if (header.Version == 2 && !ReadExactly(File, &scale, sizeof(scale)))
		return false;

	if ((scale != 1 && scale != 2 && scale != 4) || header.Count > fileSize / sizeof(Entry))
		return false;

	Scale = (int32_t)scale;
	Entries.resize(header.Count);
	if (header.Count > 0 && !ReadExactly(File, Entries.data(), Entries.size() * sizeof(Entry)))
		return false;

	for (const Entry& entry : Entries)
	{
		if (entry.Width == 0 || entry.Height == 0 || entry.Offset > fileSize || entry.Size == 0 || entry.Size > fileSize - entry.Offset)
			return false;
	}

	return true;
}

bool HdPack::Read(const Entry& entry, std::vector<uint8_t>* data)
{
	LARGE_INTEGER position;
	position.QuadPart = entry.Offset;
	data->resize(entry.Size);
	return SetFilePointerEx(File, position, nullptr, FILE_BEGIN) && ReadExactly(File, data->data(), data->size());
}

uint64_t HdPack::Hash(const uint8_t* data, size_t size)
{
	uint64_t hash = 0xCBF29CE484222325; // FNV-1a
	for (size_t i = 0; i < size; ++i)
		hash = (hash ^ data[i]) * 0x100000001B3;

	return hash;
}
