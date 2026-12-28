#include "subtitans.h"
#include "skipvideospatch.h"

SkipVideosPatch::SkipVideosPatch()
{
	GetLogger()->Informational("Constructing %s\n", __func__);

	PlayableCheckAddress = 0;
}

SkipVideosPatch::~SkipVideosPatch()
{
	GetLogger()->Informational("Destructing %s\n", __func__);
}

bool SkipVideosPatch::Validate()
{
	return PlayableCheckAddress != 0;
}

bool SkipVideosPatch::Apply()
{
	GetLogger()->Informational("%s\n", __FUNCTION__);

	// The game goes on without the video when Bink isn't available, always take that path:
	// je play; cmp [BinkHandle], edi; jne play  ->  jmp over them
	unsigned char jumpToNotPlayable[] = { 0xEB, 0x08 };
	return MemoryWriter::Write(PlayableCheckAddress, jumpToNotPlayable, sizeof(jumpToNotPlayable));
}
