// Copyright TheCovertWeb Project. All Rights Reserved.

#include "UI/CWMapController.h"

#include "Core/CWHUD.h"
#include "GameFramework/Pawn.h"
#include "Simulation/CWContentRegistrySubsystem.h"
#include "UI/CWUITheme.h"

namespace
{
	constexpr int32 MaxMapRows = 10;
	constexpr double MapMarginFrac = 0.10;
	constexpr double MinMapSpan = 1600.0;
}

void UCWMapController::Initialize(UCWHUDRootWidget* InView)
{
	View = InView;
}

void UCWMapController::Refresh(ACWHUD* InHUD, bool bOpen)
{
	BoundHUD = InHUD;
	BuildViewModel(BoundHUD, bOpen, ViewModel);
}

void UCWMapController::BuildViewModel(ACWHUD* HUD, bool bOpen, FCWMapViewModel& OutModel) const
{
	OutModel = FCWMapViewModel();
	OutModel.bVisible = bOpen;
	OutModel.BrandText = FText::FromString(TEXT("THE COVERT WEB // 地图"));
	const FString MapTitle = HUD
		? UCWContentRegistrySubsystem::ResolveMetadataString(HUD, FName(TEXT("HUD.Map.Title")), TEXT("区域态势图"))
		: TEXT("区域态势图");
	const FString MapSubtitle = HUD
		? UCWContentRegistrySubsystem::ResolveMetadataString(HUD, FName(TEXT("HUD.Map.Subtitle")), TEXT("AREA SURVEY · 区域态势"))
		: TEXT("AREA SURVEY · 区域态势");
	const FString MapStatus = HUD
		? UCWContentRegistrySubsystem::ResolveMetadataString(HUD, FName(TEXT("HUD.Map.Status")), TEXT(""))
		: TEXT("");
	OutModel.TitleText = FText::FromString(MapTitle);
	OutModel.SubtitleText = FText::FromString(MapSubtitle);
	OutModel.StatusText = FText::FromString(MapStatus);
	OutModel.StatusColor = CWUITheme::GoldTitle;
	OutModel.LegendTitleText = FText::FromString(TEXT("地标索引"));
	OutModel.LegendSubtitleText = FText::FromString(TEXT("TRACKED LOCATIONS"));
	OutModel.LegendEmptyText = FText::FromString(TEXT("尚未记录任何地标。"));
	OutModel.FooterText = FText::FromString(TEXT("[Esc / M] 关闭地图　·　点击页签切换档案页"));
	OutModel.PlayerLabelText = FText::FromString(TEXT("你"));
	if (!HUD || !bOpen)
	{
		return;
	}

	FVector PlayerLocation = FVector::ZeroVector;
	bool bHasPlayer = false;
	if (const APawn* Pawn = HUD->GetOwningPawn())
	{
		PlayerLocation = Pawn->GetActorLocation();
		bHasPlayer = true;
	}

	const TArray<FCWCompassPOI>& Tracked = HUD->TrackedPOIs;
	const int32 RowCount = FMath::Min(Tracked.Num(), MaxMapRows);

	// World convention matching UE left-handed frame (+Y = North/Up, -Y = South/Down, -X = East/Right, +X = West/Left)
	// so turning right in 3D matches moving right on both the compass bar and top-down map.
	// Optional pack metadata HUD.Map.BoundsMinX/MaxX/MinY/MaxY locks projection to fixed backdrop texture bounds.
	const FString MinXStr = UCWContentRegistrySubsystem::ResolveMetadataString(HUD, FName(TEXT("HUD.Map.BoundsMinX")), TEXT(""));
	const FString MaxXStr = UCWContentRegistrySubsystem::ResolveMetadataString(HUD, FName(TEXT("HUD.Map.BoundsMaxX")), TEXT(""));
	const FString MinYStr = UCWContentRegistrySubsystem::ResolveMetadataString(HUD, FName(TEXT("HUD.Map.BoundsMinY")), TEXT(""));
	const FString MaxYStr = UCWContentRegistrySubsystem::ResolveMetadataString(HUD, FName(TEXT("HUD.Map.BoundsMaxY")), TEXT(""));
	FVector2D Center;
	double Range = MinMapSpan;
	if (!MinXStr.IsEmpty() && !MaxXStr.IsEmpty() && !MinYStr.IsEmpty() && !MaxYStr.IsEmpty())
	{
		const double BMinX = FCString::Atod(*MinXStr);
		const double BMaxX = FCString::Atod(*MaxXStr);
		const double BMinY = FCString::Atod(*MinYStr);
		const double BMaxY = FCString::Atod(*MaxYStr);
		Center = FVector2D((BMinX + BMaxX) * 0.5, (BMinY + BMaxY) * 0.5);
		Range = FMath::Max3(BMaxX - BMinX, BMaxY - BMinY, MinMapSpan);
	}
	else
	{
		FVector2D MinXY(PlayerLocation.X, PlayerLocation.Y);
		FVector2D MaxXY(PlayerLocation.X, PlayerLocation.Y);
		for (int32 Index = 0; Index < RowCount; ++Index)
		{
			MinXY.X = FMath::Min(MinXY.X, Tracked[Index].WorldLocation.X);
			MinXY.Y = FMath::Min(MinXY.Y, Tracked[Index].WorldLocation.Y);
			MaxXY.X = FMath::Max(MaxXY.X, Tracked[Index].WorldLocation.X);
			MaxXY.Y = FMath::Max(MaxXY.Y, Tracked[Index].WorldLocation.Y);
		}
		Center = (MinXY + MaxXY) * 0.5;
		const double Span = FMath::Max3(
			static_cast<double>(MaxXY.X - MinXY.X),
			static_cast<double>(MaxXY.Y - MinXY.Y),
			MinMapSpan);
		Range = Span * (1.0 + MapMarginFrac * 2.0);
	}

	auto ToNormalized = [Center, Range](const FVector& World) -> FVector2D
	{
		const double NX = 0.5 - (World.X - Center.X) / Range;
		const double NY = 0.5 - (World.Y - Center.Y) / Range;
		return FVector2D(
			FMath::Clamp(NX, 0.05, 0.95),
			FMath::Clamp(NY, 0.05, 0.95));
	};

	OutModel.bShowPlayer = bHasPlayer;
	if (bHasPlayer)
	{
		OutModel.PlayerNormalized = ToNormalized(PlayerLocation);
	}

	OutModel.Pois.Reserve(RowCount);
	for (int32 Index = 0; Index < RowCount; ++Index)
	{
		const FCWCompassPOI& Poi = Tracked[Index];
		FCWMapPoiViewModel Row;
		Row.bVisible = true;
		Row.Name = FText::FromName(Poi.Name);
		Row.Color = Poi.MarkerColor;
		Row.NormalizedPosition = ToNormalized(Poi.WorldLocation);
		const double Meters = bHasPlayer
			? FVector::Dist2D(Poi.WorldLocation, PlayerLocation) / 100.0
			: 0.0;
		Row.DistanceText = FText::FromString(FString::Printf(TEXT("%.0f m"), Meters));
		OutModel.Pois.Add(Row);
	}
}
