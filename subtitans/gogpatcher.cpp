#include "subtitans.h"
#include "nativeresolutionpatch.h"
#include "sleepwellpatch.h"
#include "ddrawreplacementpatch.h"
#include "movieheapcorruptionpatch.h"
#include "scrollpatch.h"
#include "missionskippatch.h"
#include "textencodingpatch.h"
#include "hdspritespatch.h"
#include "hdinterface.h"
#include "hdlandscape.h"
#include "skipvideospatch.h"
#include "smoothmotionpatch.h"
#include "menubackground.h"
#include "interfacescalepatch.h"
#include "testmode.h"
#include "gogpatcher.h"

GOGPatcher::GOGPatcher(uint32_t baseOffset)
{
	_baseOffset = baseOffset;
}

GOGPatcher::~GOGPatcher()
{

}

void GOGPatcher::Configure()
{
#define RELOC_ADDR(originalAddress) originalAddress - Shared::IMAGE_BASE + _baseOffset

	auto renderingBackend = GetConfiguration()->GetInt32(L"FEATURE", L"Renderer", Global::RenderingBackend::Automatic);

	if (renderingBackend != Global::RenderingBackend::DirectDraw)
	{
		// The display scaling of Windows would hide the real size of the screen
		SetProcessDPIAware();
		Global::UpdateMonitorSize();
	}

	Global::RenderWidth = GetConfiguration()->GetInt32(L"SETTING", L"Width", 0);
	if (Global::RenderWidth == 0)
		Global::RenderWidth = Global::MonitorWidth;

	Global::RenderHeight = GetConfiguration()->GetInt32(L"SETTING", L"Height", 0);
	if (Global::RenderHeight == 0)
		Global::RenderHeight = Global::MonitorHeight;

	// Wider screens show a 16:9 picture with black bars at its sides. 1366x768 and the like count as 16:9
	const int32_t widest = Global::RenderHeight * 16 / 9;
	if (Global::RenderWidth > widest + 8)
		Global::RenderWidth = widest & ~3;

	// Always enable the improved frames per second limiter when DirectDraw isn't used
	// The alternative renderers are listening to the events published by SleepWellPatch
	if (renderingBackend != Global::RenderingBackend::DirectDraw ||
		GetConfiguration()->GetBoolean(L"FIX", L"ImprovedFPSLimiter", true))
	{
		auto sleepWellPatch = new SleepWellPatch();
		sleepWellPatch->DetourAddress = RELOC_ADDR(0x006E5064);
		sleepWellPatch->FrameLimitMemoryAddress = RELOC_ADDR(0x00807654);
		sleepWellPatch->DisableOriginalLimiterSleepAddress = RELOC_ADDR(0x006E508B);
		sleepWellPatch->MessageLoopAddress = RELOC_ADDR(0x006E50BA);
		_patches.push_back(sleepWellPatch);
	}

	if (renderingBackend == Global::RenderingBackend::DirectDraw)
	{
		GetLogger()->Informational("Using DirectDraw\n");
	}
	else
	{
		GetLogger()->Informational("Using a DirectDraw replacement\n");

		auto ddrawReplacementPatch = new DDrawReplacementPatch();
		ddrawReplacementPatch->DDrawDetourAddress = RELOC_ADDR(0x006B9981);
		ddrawReplacementPatch->DInputDetourAddress = RELOC_ADDR(0x0071B2BE);
		ddrawReplacementPatch->WindowRegisterClassDetourAddress = RELOC_ADDR(0x0056AEC7);
		ddrawReplacementPatch->WindowCreateDetourAddress = RELOC_ADDR(0x0056AF13);
		ddrawReplacementPatch->WindowResizeDetourAddress = RELOC_ADDR(0x0056D912);
		ddrawReplacementPatch->VideoFormatCheckDetourAddress = RELOC_ADDR(0x006C2A00);
		ddrawReplacementPatch->BlockPictureCallAddress = RELOC_ADDR(0x0056CDA1);
		ddrawReplacementPatch->VideoScalingAddress = RELOC_ADDR(0x006C3D97);
		ddrawReplacementPatch->DInputAbsolutePositioningDetourAddress = RELOC_ADDR(0x0071B6CC);
		ddrawReplacementPatch->ForceSoftwareRendering = renderingBackend == Global::RenderingBackend::Software;
		ddrawReplacementPatch->DInputReplacement = GetConfiguration()->GetBoolean(L"FEATURE", L"CustomInput", true);
		_patches.push_back(ddrawReplacementPatch);

		Global::RetroShader = GetConfiguration()->GetBoolean(L"FEATURE", L"RetroShader", false);
		Global::SmoothFog = GetConfiguration()->GetBoolean(L"FEATURE", L"SmoothFog", true);

		// Only the OpenGL renderer can show them, the others keep showing the original sprites
		if (GetConfiguration()->GetBoolean(L"FEATURE", L"HdSprites", false))
		{
			auto hdSpritesPatch = new HdSpritesPatch();
			hdSpritesPatch->BeforeDrawDetourAddress = RELOC_ADDR(0x006F3A60);
			hdSpritesPatch->AfterDrawDetourAddress = RELOC_ADDR(0x006F4DC1);
			hdSpritesPatch->CopyDetourAddress = RELOC_ADDR(0x006CEA60);
			hdSpritesPatch->ClipRectangleAddress = RELOC_ADDR(0x00856FD0);
			hdSpritesPatch->SurfaceBufferAddress = RELOC_ADDR(0x00857004);
			hdSpritesPatch->SurfacePitchAddress = RELOC_ADDR(0x00857028);
			hdSpritesPatch->IsZoomedAddress = RELOC_ADDR(0x00857030);
			hdSpritesPatch->LogFrames = GetConfiguration()->GetBoolean(L"FEATURE", L"HdSpritesLog", false);
			_patches.push_back(hdSpritesPatch);

			if (GetConfiguration()->GetBoolean(L"FEATURE", L"HdLandscape", true))
			{
				auto hdLandscapePatch = new HdLandscapePatch();
				hdLandscapePatch->DrawEverythingCallAddress = RELOC_ADDR(0x006E11E9);
				hdLandscapePatch->DrawEdgeCallAddresses[0] = RELOC_ADDR(0x006E1A6B);
				hdLandscapePatch->DrawEdgeCallAddresses[1] = RELOC_ADDR(0x006E1B3F);
				hdLandscapePatch->DrawFaceCallAddress = RELOC_ADDR(0x006DDFF0);
				hdLandscapePatch->MoveCallAddress = RELOC_ADDR(0x006E1914);
				hdLandscapePatch->DrawDecorationCallAddresses[0] = RELOC_ADDR(0x006E08DF);
				hdLandscapePatch->DrawDecorationCallAddresses[1] = RELOC_ADDR(0x006E0AFA);
				hdLandscapePatch->DrawDecorationCallAddresses[2] = RELOC_ADDR(0x006E0D0F);
				hdLandscapePatch->DrawDecorationCallAddresses[3] = RELOC_ADDR(0x006E0F22);
				hdLandscapePatch->DrawDecorationOnSceneCallAddress = RELOC_ADDR(0x006EF087);
				hdLandscapePatch->AddHazeCallAddress = RELOC_ADDR(0x006ED1B9);
				hdLandscapePatch->DrawShadowCallAddress = RELOC_ADDR(0x00729764);
				hdLandscapePatch->CopyDarkCallAddress = RELOC_ADDR(0x006EBCF7);
				hdLandscapePatch->CopyFogCallAddress = RELOC_ADDR(0x006EBC31);
				hdLandscapePatch->VerticesAddress = RELOC_ADDR(0x008570A8);
				hdLandscapePatch->TextureCoordinatesAddress = RELOC_ADDR(0x00857040);
				hdLandscapePatch->PartlyShadedTableAddress = RELOC_ADDR(0x008073C8);
				hdLandscapePatch->FullyShadedTableAddress = RELOC_ADDR(0x00807560);
				hdLandscapePatch->LogDrawing = GetConfiguration()->GetBoolean(L"FEATURE", L"HdSpritesLog", false);
				_patches.push_back(hdLandscapePatch);
			}

			if (GetConfiguration()->GetBoolean(L"FEATURE", L"HdInterface", true))
			{
				auto hdInterfacePatch = new HdInterfacePatch();
				hdInterfacePatch->CreateBitmapAddress = RELOC_ADDR(0x006D10F0);
				hdInterfacePatch->FreeAddress = RELOC_ADDR(0x006A4950);
				hdInterfacePatch->FillBitmapAddress = RELOC_ADDR(0x006B4170);
				hdInterfacePatch->CopyBitmapAddress = RELOC_ADDR(0x006B55F0);
				hdInterfacePatch->CopyBitmapWithKeyAddress = RELOC_ADDR(0x006B5110);
				hdInterfacePatch->DrawSpriteOnBitmapAddress = RELOC_ADDR(0x006B84D0);
				hdInterfacePatch->CopyGlassAddress = RELOC_ADDR(0x006B48E0);
				hdInterfacePatch->CopyAnimationAddress = RELOC_ADDR(0x006C5000);
				hdInterfacePatch->CopyWithKeyAddress = RELOC_ADDR(0x006CEBE0);
				hdInterfacePatch->CopyWithShadeAddress = RELOC_ADDR(0x006D0F50);
				hdInterfacePatch->DrawSpriteAddress = RELOC_ADDR(0x006D2820);
				hdInterfacePatch->MakeSpriteAddress = RELOC_ADDR(0x006B4B20);
				hdInterfacePatch->MakeColoredSpriteAddress = RELOC_ADDR(0x007521B0);
				hdInterfacePatch->DrawCharacterAddress = RELOC_ADDR(0x007116F0);
				hdInterfacePatch->DrawAnimationAddress = RELOC_ADDR(0x006C4AC0);
				hdInterfacePatch->GetPixelsAddress = RELOC_ADDR(0x006B4FA0);
				hdInterfacePatch->LogPictures = GetConfiguration()->GetBoolean(L"FEATURE", L"HdSpritesLog", false);
				_patches.push_back(hdInterfacePatch);
			}
		}

		// Only the OpenGL renderer shows the menus this way
		if (renderingBackend != Global::RenderingBackend::Software)
		{
			const bool isWide = GetConfiguration()->GetBoolean(L"FEATURE", L"WideMenus", true);
			const bool isSmooth = GetConfiguration()->GetBoolean(L"FEATURE", L"SmoothMotion", false);
			MenuBackground::Enable(isWide, isSmooth);

			// The interface in high resolution finds the background already
			if ((isWide || isSmooth) && !(GetConfiguration()->GetBoolean(L"FEATURE", L"HdSprites", false) && GetConfiguration()->GetBoolean(L"FEATURE", L"HdInterface", true)))
			{
				auto menuBackgroundPatch = new MenuBackgroundPatch();
				menuBackgroundPatch->CopyAddress = RELOC_ADDR(0x006CEA60);
				menuBackgroundPatch->DrawAnimationAddress = RELOC_ADDR(0x006C4AC0);
				menuBackgroundPatch->DrawSpriteAddress = RELOC_ADDR(0x006D2820);
				menuBackgroundPatch->CopyWithShadeAddress = RELOC_ADDR(0x006D0F50);
				_patches.push_back(menuBackgroundPatch);
			}
		}

		// 100 leaves everything as it is
		const int32_t interfaceScale = GetConfiguration()->GetInt32(L"FEATURE", L"InterfaceScale", 100);
		if (interfaceScale > 100 && ddrawReplacementPatch->DInputReplacement)
		{
			auto interfaceScalePatch = new InterfaceScalePatch();
			interfaceScalePatch->ShowPictureCallAddress = RELOC_ADDR(0x006BE7A0);
			interfaceScalePatch->DrawFrameCallAddress = RELOC_ADDR(0x006BE730);
			interfaceScalePatch->DrawOwnCallAddress = RELOC_ADDR(0x006BE577);
			interfaceScalePatch->BriefingDetourAddress = RELOC_ADDR(0x004FB8F3);
			interfaceScalePatch->DrawSpriteAddress = RELOC_ADDR(0x006D2820);
			interfaceScalePatch->SetClipAddress = RELOC_ADDR(0x006D3C30);
			interfaceScalePatch->DrawTooltipAddress = RELOC_ADDR(0x004047FF);
			interfaceScalePatch->DrawMessageAddress = RELOC_ADDR(0x00405C22);
			interfaceScalePatch->DrawWindowAddress = RELOC_ADDR(0x004057EA);
			interfaceScalePatch->PlacePictureAddress = RELOC_ADDR(0x006B3640);
			interfaceScalePatch->SceneAddress = RELOC_ADDR(0x00807598);
			interfaceScalePatch->ScreenAddress = RELOC_ADDR(0x008075A8);
			interfaceScalePatch->ViewStateAddress = RELOC_ADDR(0x0080674C);
			interfaceScalePatch->CurrentScreenAddress = RELOC_ADDR(0x00854FD4);
			interfaceScalePatch->CurrentPictureAddress = RELOC_ADDR(0x00854F44);
			interfaceScalePatch->CurrentFrameAddress = RELOC_ADDR(0x00854F68);
			interfaceScalePatch->Percent = interfaceScale;
			interfaceScalePatch->LogParts = GetConfiguration()->GetBoolean(L"FEATURE", L"InterfaceScaleLog", false);
			_patches.push_back(interfaceScalePatch);
		}

		// Needs the limiter of SleepWellPatch, which is always there with these renderers
		if (GetConfiguration()->GetBoolean(L"FEATURE", L"SmoothMotion", false))
		{
			auto smoothMotionPatch = new SmoothMotionPatch();
			smoothMotionPatch->DrawSceneAddress = RELOC_ADDR(0x006ED100);
			smoothMotionPatch->PresentAddress = RELOC_ADDR(0x006BD740);
			smoothMotionPatch->MoveCameraAddress = RELOC_ADDR(0x006E1460);
			smoothMotionPatch->SnapCameraAddress = RELOC_ADDR(0x006E1320);
			smoothMotionPatch->SetSpritePositionAddress = RELOC_ADDR(0x006EA960);
			smoothMotionPatch->SetSpriteFrameAddress = RELOC_ADDR(0x006E9A10);
			smoothMotionPatch->MovePictureAddress = RELOC_ADDR(0x006B3730);
			smoothMotionPatch->DrawPictureTableAddress = RELOC_ADDR(0x0079B0BC);
			smoothMotionPatch->MoveCameraCallAddress = RELOC_ADDR(0x004A8A40);
			smoothMotionPatch->MoveCameraDoneAddress = RELOC_ADDR(0x004A8A62);
			smoothMotionPatch->DrawFrameDetourAddress = RELOC_ADDR(0x006F373C);
			smoothMotionPatch->MeasureFrameDetourAddress = RELOC_ADDR(0x006EDC2D);
			smoothMotionPatch->SceneAddress = RELOC_ADDR(0x00807598);
			smoothMotionPatch->ScreenAddress = RELOC_ADDR(0x008075A8);
			smoothMotionPatch->ViewStateAddress = RELOC_ADDR(0x0080674C);
			smoothMotionPatch->SkippedPicturesAddress = RELOC_ADDR(0x0080673C);
			smoothMotionPatch->CameraPositionAddress = RELOC_ADDR(0x008073D0);
			smoothMotionPatch->StepLengthAddress = RELOC_ADDR(0x00807654);
			smoothMotionPatch->PicturesPerSecond = GetConfiguration()->GetInt32(L"FEATURE", L"SmoothMotionRate", 0);
			smoothMotionPatch->LogPictures = GetConfiguration()->GetBoolean(L"FEATURE", L"SmoothMotionLog", false);
			_patches.push_back(smoothMotionPatch);
		}
	}

	if (GetConfiguration()->GetBoolean(L"FEATURE", L"SkipVideos", false))
	{
		auto skipVideosPatch = new SkipVideosPatch();
		skipVideosPatch->PlayableCheckAddress = RELOC_ADDR(0x005703C3);
		_patches.push_back(skipVideosPatch);
	}

	if (GetConfiguration()->GetBoolean(L"FEATURE", L"NativeResolution", true))
	{
		auto nativeResolutionPatch = new NativeResolutionPatch();
		nativeResolutionPatch->GuiRescalerAddress = RELOC_ADDR(0x004F19E4);
		nativeResolutionPatch->QueueScreenAddress = RELOC_ADDR(0x004F845B);
		nativeResolutionPatch->ScreenInitialResizeWidthAddress = RELOC_ADDR(0x005307EB);
		nativeResolutionPatch->ScreenInitialResizeHeightAddress = RELOC_ADDR(0x005307F2);
		nativeResolutionPatch->ScreenResizeWidthCompareAddress = RELOC_ADDR(0x0056D78A);
		nativeResolutionPatch->ScreenResizeWidthAddress = RELOC_ADDR(0x0056D7F5);
		nativeResolutionPatch->ScreenResizeHeightAddress = RELOC_ADDR(0x0056D7FF);
		nativeResolutionPatch->GamefieldPresetWidthAddress = RELOC_ADDR(0x0056B1CC);
		nativeResolutionPatch->GamefieldPresetHeightAddress = RELOC_ADDR(0x0056B1D6);
		nativeResolutionPatch->GamefieldHeightReducingAddress = RELOC_ADDR(0x004F7057);
		nativeResolutionPatch->GamefieldHeightRestorationAddress = RELOC_ADDR(0x004FB487);
		nativeResolutionPatch->RepositionBottomMenuDetourAddress = RELOC_ADDR(0x004F6814);
		nativeResolutionPatch->RenameSettingsDetourAddress = RELOC_ADDR(0x0052F190);
		nativeResolutionPatch->RenameSettingsFunctionAddress = RELOC_ADDR(0x00711B70);
		nativeResolutionPatch->RedesignFrameDetourAddress = RELOC_ADDR(0x00543032);
		nativeResolutionPatch->RedesignFrameTeamIdMemoryAddress = RELOC_ADDR(0x0080874E);
		nativeResolutionPatch->RedesignFrameDrawFunctionAddress = RELOC_ADDR(0x00403738);
		nativeResolutionPatch->RepositionBriefingDetourAddress = RELOC_ADDR(0x004F6AB2);
		nativeResolutionPatch->CurrentScreenWidthAddress = RELOC_ADDR(0x00806730);
		nativeResolutionPatch->MissionResolutionDetourAddress = RELOC_ADDR(0x0057007E);
		nativeResolutionPatch->ResolutionSettingAddress = RELOC_ADDR(0x00807348);
		_patches.push_back(nativeResolutionPatch);
	}

	if (GetConfiguration()->GetBoolean(L"FIX", L"MovieHeap", true))
	{
		auto movieHeapCorruptionPatch = new MovieHeapCorruptionPatch();
		movieHeapCorruptionPatch->AllocatedMemoryOffset = RELOC_ADDR(0x00856900);
		movieHeapCorruptionPatch->StructurePointer = RELOC_ADDR(0x006D5923 + 3);
		movieHeapCorruptionPatch->StructureOffsets[0] = RELOC_ADDR(0x006D59B0 + 1);
		movieHeapCorruptionPatch->StructureOffsets[1] = RELOC_ADDR(0x006D5A0C + 1);
		movieHeapCorruptionPatch->StructureOffsets[2] = RELOC_ADDR(0x006D5A11 + 1);
		movieHeapCorruptionPatch->StructureOffsets[3] = RELOC_ADDR(0x006D5A21 + 2);
		movieHeapCorruptionPatch->StructureOffsets[4] = RELOC_ADDR(0x006D5A2D + 2);
		movieHeapCorruptionPatch->StructureOffsets[5] = RELOC_ADDR(0x006D5A33 + 1);
		movieHeapCorruptionPatch->StructureOffsets[6] = RELOC_ADDR(0x006D5A38 + 1);
		movieHeapCorruptionPatch->StructureOffsets[7] = RELOC_ADDR(0x006D5A43 + 2);
		movieHeapCorruptionPatch->StructureOffsets[8] = RELOC_ADDR(0x006D5A4F + 2);
		movieHeapCorruptionPatch->StructureOffsets[9] = RELOC_ADDR(0x006D5A55 + 2);
		movieHeapCorruptionPatch->StructureOffsets[10] = RELOC_ADDR(0x006D5A65 + 2);
		movieHeapCorruptionPatch->StructureOffsets[11] = RELOC_ADDR(0x006D5A73 + 2);
		movieHeapCorruptionPatch->StructureOffsets[12] = RELOC_ADDR(0x006D5A79 + 3);
		movieHeapCorruptionPatch->StructureOffsets[13] = RELOC_ADDR(0x006D5A84 + 1);
		movieHeapCorruptionPatch->StructureOffsets[14] = RELOC_ADDR(0x006D5A89 + 3);
		movieHeapCorruptionPatch->StructureOffsets[15] = RELOC_ADDR(0x006D5A90 + 1);
		movieHeapCorruptionPatch->StructureOffsets[16] = RELOC_ADDR(0x006D5AB4 + 1);
		movieHeapCorruptionPatch->StructureOffsets[17] = RELOC_ADDR(0x006D5ABE + 2);
		movieHeapCorruptionPatch->StructureOffsets[18] = RELOC_ADDR(0x006D5AD8 + 1);
		movieHeapCorruptionPatch->StructureOffsets[19] = RELOC_ADDR(0x006D5AE2 + 1);
		movieHeapCorruptionPatch->StructureOffsets[20] = RELOC_ADDR(0x006D5AE7 + 2);
		movieHeapCorruptionPatch->StructureOffsets[21] = RELOC_ADDR(0x006D5B1D + 1);
		movieHeapCorruptionPatch->StructureOffsets[22] = RELOC_ADDR(0x006D5B2B + 2);
		movieHeapCorruptionPatch->StructureOffsets[23] = RELOC_ADDR(0x006D5B37 + 2);
		movieHeapCorruptionPatch->StructureOffsets[24] = RELOC_ADDR(0x006D5B41 + 2);
		movieHeapCorruptionPatch->StructureOffsets[25] = RELOC_ADDR(0x006D5BDE + 1);
		movieHeapCorruptionPatch->DetourAddress = RELOC_ADDR(0x006D599C);
		_patches.push_back(movieHeapCorruptionPatch);
	}

	if (GetConfiguration()->GetBoolean(L"FIX", L"SmoothScroll", true))
	{
		auto scrollPatch = new ScrollPatch();
		scrollPatch->UpdateRateAddress = RELOC_ADDR(0x004AB083 + 2);
		scrollPatch->DetourAddress = RELOC_ADDR(0x004AB0EF);
		scrollPatch->OriginalSpeedModifiersAddress = RELOC_ADDR(0x007AC584);
		_patches.push_back(scrollPatch);
	}

	auto textCodePage = GetConfiguration()->GetInt32(L"FIX", L"TextCodePage", 0);
	if (textCodePage != 0)
		_patches.push_back(new TextEncodingPatch(textCodePage));

	if (GetConfiguration()->GetBoolean(L"FEATURE", L"MissionSkipCheat", true))
	{
		auto missionSkipPatch = new MissionSkipPatch();
		missionSkipPatch->AddCheatCodeDetourAddress = RELOC_ADDR(0x00522B66);
		missionSkipPatch->AddCheatCodeAlternativeReturnAddress = RELOC_ADDR(0x00522B85);
		missionSkipPatch->FullMapPathDetourAddress = RELOC_ADDR(0x00593442);
		missionSkipPatch->RelativeMapPathDetourAddress = RELOC_ADDR(0x00593476);
		missionSkipPatch->CurrentMapNameVariable = RELOC_ADDR(0x0080EF1E);
		missionSkipPatch->CheatValidationFunctionAddress = RELOC_ADDR(0x0072E6F0);
		_patches.push_back(missionSkipPatch);
	}

#undef RELOC_ADDR
}