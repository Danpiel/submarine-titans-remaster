#include "subtitans.h"
#include "importtable.h"

bool ImportTable::Replace(const char* library, const char* name, void* replacement)
{
	uint8_t* module = (uint8_t*)GetModuleHandle(NULL);
	auto dosHeader = (IMAGE_DOS_HEADER*)module;
	auto ntHeaders = (IMAGE_NT_HEADERS*)(module + dosHeader->e_lfanew);
	auto directory = ntHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
	if (directory.VirtualAddress == 0)
		return false;

	for (auto descriptor = (IMAGE_IMPORT_DESCRIPTOR*)(module + directory.VirtualAddress); descriptor->Name != 0; ++descriptor)
	{
		if (_stricmp((char*)module + descriptor->Name, library) != 0 || descriptor->OriginalFirstThunk == 0)
			continue;

		auto nameThunk = (IMAGE_THUNK_DATA*)(module + descriptor->OriginalFirstThunk);
		auto address = (IMAGE_THUNK_DATA*)(module + descriptor->FirstThunk);
		for (; nameThunk->u1.AddressOfData != 0; ++nameThunk, ++address)
		{
			if (IMAGE_SNAP_BY_ORDINAL(nameThunk->u1.Ordinal))
				continue;

			auto importByName = (IMAGE_IMPORT_BY_NAME*)(module + nameThunk->u1.AddressOfData);
			if (strcmp((char*)importByName->Name, name) != 0)
				continue;

			return MemoryWriter::Write((unsigned long)&address->u1.Function, (unsigned char*)&replacement, sizeof(replacement));
		}
	}

	return false;
}
