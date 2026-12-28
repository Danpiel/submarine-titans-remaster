#pragma once
#include "patch.h"

// Leaves out all videos: at the start of the game, before a campaign and between missions
class SkipVideosPatch : public Patch {
public:
	SkipVideosPatch();
	virtual ~SkipVideosPatch();

	bool Validate() override;
	bool Apply() override;

	const wchar_t* ErrorMessage() override { return L"Failed to apply the skip videos patch"; }

	unsigned long PlayableCheckAddress;
};
