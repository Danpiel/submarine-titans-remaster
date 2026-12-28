#pragma once
#include "patch.h"

// The game handles text as single bytes in the code page of its language (1251 for the Russian release),
// but Windows converts it with the system code page. On any other system locale, or with the UTF-8 one,
// the text turns into garbage. This patch does the conversion with a fixed code page instead.
class TextEncodingPatch : public Patch {
public:
	TextEncodingPatch(uint32_t codePage);
	virtual ~TextEncodingPatch();

	bool Validate() override;
	bool Apply() override;

	const wchar_t* ErrorMessage() override { return L"Failed to apply the text encoding patch"; }

private:
	uint32_t CodePage;
};
