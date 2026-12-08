#include "App/S2CHud.h"
#include "S2CUiStyle.h"
#include "Algo/Count.h"
#include <limits>
#include "S2CUiWidgets.h"
#include "Widgets/Layout/SBackgroundBlur.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Input/DragAndDrop.h"
#include "Rendering/DrawElements.h"

#include "App/S2CLibrary.h"
#include "Async/Async.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Show/S2CScreenArt.h"
#include "Show/S2CTrackMeta.h"
#include "Widgets/Images/SImage.h"
#include "App/S2CVenues.h"
#include "Audio/S2CAudioSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/InputSettings.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Show/S2CShowDirector.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STreeView.h"

using S2C::EHudPanel;

// Laid out as Chrome lays out the web app at 1920 x 1080: every line of text is a CSS line box (Tailwind's
// line-height 1.5 unless the class says otherwise) with the font's ascent + descent centred in it, borders sit
// outside the padding, and letter spacing also follows the last letter.
namespace
{
	const auto Accent = S2CUi::Accent();
	const auto Ink = S2CUi::N200();
	const auto Dim = S2CUi::N400();
	const auto Faint = S2CUi::N600();
	using S2CUi::Fill;
	using S2CUi::White;
	using S2CUi::Srgb;
	// show.js PARTS order; the desk lays them out as lightDesk.js DESK
	const auto Parts = TArray<FString>{TEXT("INTRO"), TEXT("VERSE"), TEXT("PRE"), TEXT("CHORUS"), TEXT("POST"), TEXT("BREAK"), TEXT("BRIDGE"), TEXT("DANCE"), TEXT("SOLO"), TEXT("OUTRO"), TEXT("INTERLUDE")};
	/** Size in CSS px, tracking in thousandths of an em. */
	FSlateFontInfo Mono(float Size, int32 Spacing = 200) { return S2CUi::Mono(Size, Spacing / 1000.f); }
	/** A face that inherits its parent's tracking: CSS em tracking computes to px at the parent's size. */
	FSlateFontInfo MonoPx(float Size, float TrackPx, int32 Weight = 400) { return S2CUi::Mono(Size, TrackPx / Size, Weight); }
	FSlateFontInfo Light(float Size, float TrackEm = 0.f) { return S2CUi::Tight(Size, 300, TrackEm); }
	const FSlateBrush* Outline(const FLinearColor& Line, const FLinearColor& Inside = FLinearColor::Transparent, float Radius = 0.f) { return S2CUi::Box(Line, Inside, Radius); }
	const FButtonStyle& Bare() { return S2CUi::Flat(0.f); }
	FText T(const TCHAR* S) { return FText::FromString(S); }
	// Tailwind 3.4 drops an opacity modifier on an arbitrary oklch colour: bg-[oklch(...)]/10 draws nothing and
	// border-[oklch(...)]/60 leaves the preflight border colour, gray-200. What Chrome shows is what is copied here.
	const FLinearColor TwBorder = Srgb(0xE5E7EB);

	/** One CSS line: Px * Leading high with the text centred, the trailing letter space kept. */
	TSharedRef<SWidget> Line(TAttribute<FText> Text, const FSlateFontInfo& F, TAttribute<FSlateColor> C, float Leading = 1.5f,
		ETextJustify::Type Justify = ETextJustify::Left, bool bEllipsis = false, bool bTrail = true)
	{
		return SNew(SBox).HeightOverride(F.Size / .75f * Leading).VAlign(VAlign_Center)
			.Padding(FMargin(0, 0, bTrail ? S2CUi::Trailing(F) : 0.f, 0))
			[
				SNew(STextBlock).Text(Text).Font(F).ColorAndOpacity(C).Justification(Justify)
				.OverflowPolicy(bEllipsis ? ETextOverflowPolicy::Ellipsis : ETextOverflowPolicy::Clip)
			];
	}

	TAttribute<FSlateColor> Pick(TAttribute<bool> When, const FLinearColor& On, const FLinearColor& Off)
	{
		return MakeAttributeLambda([When, On, Off] { return FSlateColor(When.Get() ? On : Off); });
	}

	/** A button whose content reads its own hover (Tailwind hover: and group-hover:). Disabled is a state, not
	 *  Slate's disabled tint, which would change the web's colours. */
	TSharedRef<SButton> Hoverable(const FButtonStyle& Style, FMargin Pad, TFunction<void()> OnClick,
		TFunctionRef<TSharedRef<SWidget>(TAttribute<bool>)> Build, TAttribute<bool> Enabled = true)
	{
		TSharedRef<SButton> B = SNew(SButton).ButtonStyle(&Style).ContentPadding(Pad)
			.OnClicked_Lambda([OnClick, Enabled] { if (OnClick && Enabled.Get()) OnClick(); return FReply::Handled(); });
		const TWeakPtr<SButton> Weak = B;
		B->SetContent(Build(MakeAttributeLambda([Weak, Enabled] { const TSharedPtr<SButton> P = Weak.Pin(); return P && P->IsHovered() && Enabled.Get(); })));
		return B;
	}

	/** A 1 px rule (border-t / border-b). */
	TSharedRef<SWidget> Rule(const FLinearColor& C, bool bVertical = false)
	{
		return SNew(SBox).HeightOverride(bVertical ? FOptionalSize() : FOptionalSize(1.f)).WidthOverride(bVertical ? FOptionalSize(1.f) : FOptionalSize())
			[ SNew(SBorder).Padding(0).BorderImage(Fill(C)) ];
	}

	class FS2CQueueDrag : public FDragDropOperation
	{
	public:
		DRAG_DROP_OPERATOR_TYPE(FS2CQueueDrag, FDragDropOperation)
		using FDragDropOperation::Construct;
		int32 From = 0;
		bool bDraft = false;
		virtual TSharedPtr<SWidget> GetDefaultDecorator() const override
		{
			return SNew(STextBlock).Text(T(TEXT("⋮⋮"))).Font(Mono(13, 0)).ColorAndOpacity(Accent);
		}
	};

	/**
	 * A queue row that drags and clicks without being selected. STableRow only starts drag detection (and takes the
	 * mouse, which its click needs) when the list has a selection mode; the queues have none (no selected look), so
	 * dragging to reorder and clicking a row to jump to it did nothing.
	 */
	class SS2CQueueRow : public STableRow<TSharedPtr<int32>>
	{
	public:
		virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
		{
			FReply Reply = STableRow::OnMouseButtonDown(MyGeometry, MouseEvent);
			if (!Reply.IsEventHandled() && MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				bDragWasDetected = false;
				return FReply::Handled().DetectDrag(SharedThis(this), EKeys::LeftMouseButton).CaptureMouse(SharedThis(this));
			}
			return Reply;
		}
	};

	FString Clock(double S)
	{
		const int32 Sec = FMath::Max(0, FMath::FloorToInt(S));
		return FString::Printf(TEXT("%02d:%02d"), Sec / 60, Sec % 60);
	}

	struct FLibNode
	{
		enum EKind : uint8 { Artist, Album, Track } Kind = Artist;
		FString Label, Detail;
		TArray<int32> Tracks;                   // indices into the library
		TArray<TSharedPtr<FLibNode>> Children;
	};

	// Chrome's dashed folder border is painted separately from the button content.
	class SS2CFolderOutline : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SS2CFolderOutline) {}
			SLATE_ATTRIBUTE(bool, Hovered)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args) { Hovered = Args._Hovered; }

		FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
		int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
			FSlateWindowElementList& Draw, int32 Layer, const FWidgetStyle&, bool) const override
		{
			const FVector2f Size(Geometry.GetLocalSize());
			constexpr float Thickness = 2.f;
			constexpr float Dash = 6.f;
			const auto* Brush = Fill(FLinearColor::White);
			const FLinearColor Tint = Hovered.Get(false) ? Accent : White(.2f);
			auto Stroke = [&](bool bHorizontal, float Edge)
			{
				const float Length = bHorizontal ? Size.X : Size.Y;
				for (float Start = 0; Start < Length; Start += Dash + 4.f)
				{
					const float Extent = FMath::Min(Dash, Length - Start);
					const FVector2f Offset = bHorizontal ? FVector2f(Start, Edge) : FVector2f(Edge, Start);
					const FVector2f Rect = bHorizontal ? FVector2f(Extent, Thickness) : FVector2f(Thickness, Extent);
					FSlateDrawElement::MakeBox(Draw, Layer, Geometry.ToPaintGeometry(Rect, FSlateLayoutTransform(Offset)),
						Brush, ESlateDrawEffect::None, Tint);
				}
			};
			Stroke(true, 0);
			Stroke(true, FMath::Max(0.f, Size.Y - Thickness));
			Stroke(false, 0);
			Stroke(false, FMath::Max(0.f, Size.X - Thickness));
			return Layer;
		}

	private:
		TAttribute<bool> Hovered;
	};

	struct FOption { FString Text; int32 Value = 0; };   // Value < 0: a group header (an <optgroup> label)
}

class SS2CHud : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SS2CHud) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AS2CShowDirector>, Director)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args)
	{
		Director = Args._Director;
		if (US2CLibrarySubsystem* L = Library())
		{
			L->OnLibraryChanged.AddSP(this, &SS2CHud::RebuildTree);
			L->OnQueueChanged.AddSP(this, &SS2CHud::RebuildQueue);
		}
		const S2C::FVenueCatalog& V = S2C::FVenueCatalog::Get();
		const S2C::FRoom& Room = S2C::FVenueCatalog::Current();
		for (int32 I = 0; I < V.Venues.Num(); ++I) if (V.Venues[I].Id == Room.VenueId) SelVenue = CurVenue = I;
		SelMode = CurMode = FMath::Max(0, ModesOf(Room.VenueId).IndexOfByPredicate([&](const S2C::FRoom* R) { return R->Map == Room.Map; }));
		FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));   // album art decodes off the game thread
		ChildSlot
		[
			SNew(SOverlay)
			+ SOverlay::Slot().VAlign(VAlign_Top)[ TopBar() ]
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(40, 100, 0, 0))[ VenueInfo() ]
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(FMargin(0, 100, 40, 0))[ PlayingInfo() ]
			+ SOverlay::Slot().VAlign(VAlign_Bottom)[ BottomBar() ]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0, 0, 0, 150)[ StartHint() ]
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(40, 0, 0, 128)[ LightingPanel() ]
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0, 0, 40, 128)[ DockQueue() ]
			// SoundInfo.jsx: under the "?" (its bottom at 24 + (29 + 24) / 2 px), mt-3
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(0, 62.5f, 40, 0)
			[ SNew(SBox).WidthOverride(400).Visibility_Lambda([this] { return Open == EHudPanel::Help ? EVisibility::Visible : EVisibility::Collapsed; })[ HelpPanel() ] ]
			+ SOverlay::Slot()[ Modal(EHudPanel::Library, LibraryPanel(), 1200, 700) ]
			+ SOverlay::Slot()[ Modal(EHudPanel::Venue, VenuePanel(), 1200, 646) ]
		];
		RebuildTree();
		RebuildQueue();
		SyncSeatSelection();
	}

	void Toggle(EHudPanel P)
	{
		Open = Open == P ? EHudPanel::None : P;
		if (Open == EHudPanel::Venue) { SelVenue = CurVenue; SelMode = CurMode; SyncSeatSelection(); }
		Draft.Reset();
		Added.Reset();
		if (Open == EHudPanel::Library)
		{
			if (const auto* L = Library()) Draft = L->GetQueue();
			Added.Init(false, Draft.Num());
			DraftQueueSnapshot.Reset();
			for (const auto& Track : Draft) DraftQueueSnapshot.Add(Track.Path);
			DraftBaseCount = Draft.IsEmpty() ? 0 : 1;
		}
		RebuildQueue();
	}
	EHudPanel GetOpen() const { return Open; }

private:
	TWeakObjectPtr<AS2CShowDirector> Director;
	EHudPanel Open = EHudPanel::None;

	UGameInstance* Game() const { return Director.IsValid() ? Director->GetGameInstance() : nullptr; }
	US2CLibrarySubsystem* Library() const { UGameInstance* G = Game(); return G ? G->GetSubsystem<US2CLibrarySubsystem>() : nullptr; }
	US2CAudioSubsystem* Audio() const { UGameInstance* G = Game(); return G ? G->GetSubsystem<US2CAudioSubsystem>() : nullptr; }
	FS2CPlaybackState State() const { US2CAudioSubsystem* A = Audio(); return A ? A->GetPlaybackState() : FS2CPlaybackState(); }
	bool HasAudio() const { return !State().FilePath.IsEmpty(); }
	bool Playing() const { return Director.IsValid() && Director->IsPlaying(); }
	bool Loading() const { return Director.IsValid() && Director->IsLoading(); }
	bool AtFoh() const { return Director.IsValid() && Director->SeatBlock == TEXT("FOH"); }

	// ------------------------------------------------------------------------------------------ album art
	// FilePicker's PickerArt: the sleeve in a 36 px cell, read from the file's tags off the game thread, one per album
	TMap<FString, TSharedPtr<FSlateDynamicImageBrush>> Art;
	TSet<FString> ArtPending;
	static FString AlbumKey(const FS2CLibraryTrack& Track) { return Track.Artist + TEXT("|") + Track.Album; }
	const FSlateBrush* ArtFor(const FS2CLibraryTrack& Track)
	{
		if (Track.Path.IsEmpty()) return nullptr;
		const FString Key = AlbumKey(Track);
		if (const TSharedPtr<FSlateDynamicImageBrush>* Found = Art.Find(Key)) return Found->Get();
		if (ArtPending.Contains(Key)) return nullptr;
		ArtPending.Add(Key);
		const TWeakPtr<SS2CHud> Weak = StaticCastSharedRef<SS2CHud>(AsShared());
		Async(EAsyncExecution::ThreadPool, [Weak, Key, Path = Track.Path]
		{
			FS2CTrackMeta Meta;
			S2C::ReadTrackMeta(Path, Meta);
			S2C::FSleeve Sleeve;
			TArray<uint8> Bgra;
			if (Meta.Picture.Num() && S2C::DecodeSleeve(Meta.Picture, Sleeve, 72) && Sleeve.IsValid())
			{
				Bgra.SetNumUninitialized(Sleeve.Pixels.Num() * 4);
				for (int32 I = 0; I < Sleeve.Pixels.Num(); ++I)
				{
					const FColor& C = Sleeve.Pixels[I];
					Bgra[I * 4] = C.B; Bgra[I * 4 + 1] = C.G; Bgra[I * 4 + 2] = C.R; Bgra[I * 4 + 3] = 255;
				}
			}
			const int32 Size = Sleeve.Size;
			AsyncTask(ENamedThreads::GameThread, [Weak, Key, Bgra = MoveTemp(Bgra), Size]
			{
				const TSharedPtr<SS2CHud> Self = Weak.Pin();
				if (!Self) return;
				TSharedPtr<FSlateDynamicImageBrush> Brush;
				if (Bgra.Num() && Size > 0)
					Brush = FSlateDynamicImageBrush::CreateWithImageData(FName(*FString::Printf(TEXT("S2CArt_%08x"), GetTypeHash(Key))), FVector2D(Size, Size), Bgra);
				Self->Art.Add(Key, Brush);
				Self->ArtPending.Remove(Key);
				Self->RebuildQueue();
			});
		});
		return nullptr;
	}

	FText TitleText() const
	{
		return Director.IsValid() && !Director->CurrentTitle.IsEmpty() ? FText::FromString(Director->CurrentTitle) : T(TEXT("no file loaded"));
	}
	FString VenueName() const
	{
		const auto& Vs = S2C::FVenueCatalog::Get().Venues;
		return Vs.IsValidIndex(CurVenue) ? Vs[CurVenue].Name : FString(TEXT("Dome"));
	}

	// ------------------------------------------------------------------------------------------ top bar
	// TopBar.jsx: px-10 pt-6 pb-4, border-b white/5, bg-black/40 backdrop-blur-sm, mono 13 px tracking 0.2em uppercase
	TSharedRef<SWidget> TopBar()
	{
		const FSlateFontInfo Bar = Mono(13);
		auto Picker = [this, Bar](const TCHAR* Caption, TAttribute<FText> Value, EHudPanel P)
		{
			return Hoverable(S2CUi::Flat(.05f, 4.f), FMargin(12, 6), [this, P] { Toggle(P); }, [&](TAttribute<bool> H) -> TSharedRef<SWidget>
			{
				return SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)[ Line(T(Caption), Bar, S2CUi::N500()) ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[ SNew(SBox).MaxDesiredWidth(420)[ Line(Value, S2CUi::Tight(15), Ink, 1.5f, ETextJustify::Left, true) ] ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)[ Line(T(TEXT("▾")), Bar, Pick(H, S2CUi::N300(), Faint)) ];
			});
		};
		return SNew(SBackgroundBlur).BlurStrength(4).Padding(0)
		[
			SNew(SBorder).Padding(0).BorderImage(Fill(FLinearColor(0, 0, 0, .40f)))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(40, 24, 40, 16))
				[
					SNew(SBox).HeightOverride(29)   // the effects switch (17 + 2 x 6) is the row's tallest flow item
					[
						SNew(SOverlay)
						+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)[ SNew(SS2CMark).Color(Accent) ]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Line(T(TEXT("SONG2CONCERT")), Bar, S2CUi::N300()) ]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 0, 0)[ Line(T(TEXT("V1.0")), Bar, Faint) ]
						]
						// the pickers in the bar's exact middle (absolute; a flex container centres it on the cross axis)
						+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Picker(TEXT("FILE"), MakeAttributeSP(this, &SS2CHud::TitleText), EHudPanel::Library) ]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0)[ SNew(SBox).WidthOverride(1).HeightOverride(12)[ SNew(SBorder).Padding(0).BorderImage(Fill(White(.15f))) ] ]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Picker(TEXT("VENUE"), MakeAttributeLambda([this] { return FText::FromString(VenueName()); }), EHudPanel::Venue) ]
						]
						+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Center)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 16, 0)
							[
								Hoverable(S2CUi::Flat(.05f, 4.f), FMargin(6), [this] { if (Director.IsValid()) Director->SetEffects(!Director->GetEffects()); },
									[this](TAttribute<bool> H) -> TSharedRef<SWidget>
									{
										return SNew(SS2CMark).Kind(SS2CMark::EKind::Effects).Size(17)
											.On_Lambda([this] { return Director.IsValid() && Director->GetEffects(); })
											.Color_Lambda([this, H] { return Director.IsValid() && Director->GetEffects() ? Accent : H.Get() ? Dim : Faint; });
									})
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[
								SNew(SBox).WidthOverride(24).HeightOverride(24)
								[
									Hoverable(Bare(), FMargin(0), [this] { Toggle(EHudPanel::Help); }, [this](TAttribute<bool> H) -> TSharedRef<SWidget>
									{
										auto Lit = [this, H] { return H.Get() || Open == EHudPanel::Help; };
										return SNew(SBorder).Padding(0).HAlign(HAlign_Center).VAlign(VAlign_Center)
											.BorderImage_Lambda([Lit] { return Outline(TwBorder, Lit() ? Accent : FLinearColor::Transparent, 12); })
											[ SNew(SS2CMark).Kind(SS2CMark::EKind::Help).Size(12).Color_Lambda([Lit] { return Lit() ? FLinearColor::Black : Accent; }) ];
									})
								]
							]
							// quit the app (a desktop build has no browser tab to close): the same 24 px cell as help, an X
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 0, 0)
							[
								SNew(SBox).WidthOverride(24).HeightOverride(24).ToolTipText(T(TEXT("Quit Song2Concert")))
								[
									Hoverable(Bare(), FMargin(0), [this]
									{
										APlayerController* PC = Director.IsValid() && Director->GetWorld() ? Director->GetWorld()->GetFirstPlayerController() : nullptr;
										UKismetSystemLibrary::QuitGame(Director.IsValid() ? Director.Get() : nullptr, PC, EQuitPreference::Quit, false);
									}, [](TAttribute<bool> H) -> TSharedRef<SWidget>
									{
										return SNew(SBorder).Padding(0).HAlign(HAlign_Fill).VAlign(VAlign_Fill)
											.BorderImage_Lambda([H] { return Outline(TwBorder, H.Get() ? Srgb(0xff4a3d) : FLinearColor::Transparent, 12); })
											[ SNew(SS2CMark).Kind(SS2CMark::EKind::Close).Size(24).Color_Lambda([H] { return H.Get() ? FLinearColor::White : S2CUi::N300(); }) ];
									})
								]
							]
						]
					]
				]
				+ SVerticalBox::Slot().AutoHeight()[ Rule(White(.05f)) ]
			]
		];
	}

	// ------------------------------------------------------------------------------------------ side panels
	// Panels.jsx LeftDataPanel: mono 12 px tracking 0.2em; the name Inter Tight 300 34 px tracking-tight leading-tight
	TSharedRef<SWidget> VenueInfo()
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)[ Line(T(TEXT("VENUE")), Mono(12), S2CUi::N300()) ]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 4, 0, 0)
			[ Line(MakeAttributeLambda([this] { return FText::FromString(VenueName()); }), Light(34, -.025f), FLinearColor::White, 1.25f) ]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 8, 0, 0)
			[
				Hoverable(Bare(), FMargin(0), [this] { Toggle(EHudPanel::Venue); }, [this](TAttribute<bool> H) -> TSharedRef<SWidget>
				{
					return SNew(SBorder).Padding(FMargin(11, 5))
						.BorderImage_Lambda([H] { return Outline(White(.15f), Srgb(0, .50f)); })
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
							[ Line(MakeAttributeLambda([this] { return Director.IsValid() ? FText::FromString(Director->SeatBlock) : FText::GetEmpty(); }), Mono(11, 150), Accent) ]
							+ SHorizontalBox::Slot().AutoWidth()
							[ Line(MakeAttributeLambda([this] { return !Director.IsValid() ? FText::GetEmpty() : AtFoh() ? T(TEXT("ARENA")) : FText::FromString(FString::Printf(TEXT("ROW %s · SEAT %d"), *S2C::FVenueCatalog::Get().RowLabel(Director->SeatRow), Director->SeatNum)); }),
								Mono(11, 150), Pick(H, FLinearColor::White, S2CUi::N300())) ]
						];
				})
			];
	}

	// Panels.jsx RightDataPanel: right-aligned, max 300 px. The title keeps the panel's 2.4 px tracking (an em of
	// the 12 px parent), leading-tight; album and artist are tracking-normal.
	TSharedRef<SWidget> PlayingInfo()
	{
		auto Has = [this](FString AS2CShowDirector::* Field) { return MakeAttributeLambda([this, Field] { return Director.IsValid() && !(Director.Get()->*Field).IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed; }); };
		return SNew(SBox).MaxDesiredWidth(300)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)[ Line(T(TEXT("PLAYING")), Mono(12), S2CUi::N300(), 1.5f, ETextJustify::Right) ]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 4, 0, 0)
				[ Line(MakeAttributeSP(this, &SS2CHud::TitleText), Light(22, 2.4f / 22.f), FLinearColor::White, 1.25f, ETextJustify::Right, true) ]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 6, 0, 0)
				[ SNew(SBox).Visibility(Has(&AS2CShowDirector::CurrentAlbum))
					[ Line(MakeAttributeLambda([this] { return Director.IsValid() ? FText::FromString(Director->CurrentAlbum) : FText::GetEmpty(); }), Mono(12, 0), S2CUi::N500(), 1.5f, ETextJustify::Right, true) ] ]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 4, 0, 0)
				[ SNew(SBox).Visibility(Has(&AS2CShowDirector::CurrentArtist))
					[ Line(MakeAttributeLambda([this] { return Director.IsValid() ? FText::FromString(Director->CurrentArtist) : FText::GetEmpty(); }), Mono(11, 0), Faint, 1.5f, ETextJustify::Right, true) ] ]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 6, 0, 0)
				[ SNew(SBox).Visibility_Lambda([this] { return Loading() || !Director.IsValid() || Director->CurrentTitle.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed; })
					[ Line(MakeAttributeLambda([this] { return T(Loading() ? TEXT("LOADING…") : TEXT("PRESS O OR FILE TO CHOOSE MUSIC")); }), Mono(12),
						MakeAttributeLambda([this] { return FSlateColor(Loading() ? Accent : S2CUi::N500()); }), 1.5f, ETextJustify::Right, true) ] ]
			];
	}

	// App.jsx: the start hint over the scene, bottom 150 px, until a file plays
	TSharedRef<SWidget> StartHint()
	{
		return SNew(SBox).Visibility_Lambda([this] { return HasAudio() ? EVisibility::Collapsed : EVisibility::Visible; })
			[
				Hoverable(Bare(), FMargin(0), [this] { Toggle(EHudPanel::Library); }, [](TAttribute<bool> H) -> TSharedRef<SWidget>
				{
					return SNew(SBorder).Padding(FMargin(21, 11)).BorderImage_Lambda([H] { return Outline(TwBorder, H.Get() ? Accent : FLinearColor::Transparent); })
						[ Line(T(TEXT("↓ CHOOSE A FLAC / WAV TO BEGIN")), Mono(10, 300), Pick(H, FLinearColor::Black, Accent)) ];
				})
			];
	}

	// ------------------------------------------------------------------------------------------ transport
	// BottomTransport.jsx: border-t white/10, px-10 py-6, gap-8, bg-black/70 backdrop-blur-md, mono 13 px 0.2em neutral-400
	float LastVolume = .85f;
	float Wet = 62.f, Volume = .85f;

	TSharedRef<SWidget> BottomBar()
	{
		const FSlateFontInfo Bar = Mono(13);
		const FSlateFontInfo Small = MonoPx(12, 2.6f);   // text-[12px] keeps the bar's 2.6 px tracking
		auto Round = [this](TFunction<void()> Do, const TCHAR* Glyph, TAttribute<bool> Enabled)
		{
			return SNew(SBox).WidthOverride(36).HeightOverride(36)
				[
					Hoverable(Bare(), FMargin(0), Do, [Glyph, Enabled](TAttribute<bool> H) -> TSharedRef<SWidget>
					{
						// disabled:opacity-30 on the whole button
						return SNew(SBorder).Padding(0).HAlign(HAlign_Center).VAlign(VAlign_Center)
							.BorderImage_Lambda([H, Enabled] { return Outline(White((H.Get() ? .6f : .25f) * (Enabled.Get() ? 1.f : .3f)), FLinearColor::Transparent, 18); })
							[ Line(T(Glyph), MonoPx(12, 2.6f), MakeAttributeLambda([Enabled] { FLinearColor C = Dim; C.A = Enabled.Get() ? 1.f : .3f; return FSlateColor(C); }), 16.f / 12.f) ];   // text-xs: 12 px on a 16 px line
					}, Enabled)
				];
		};
		auto Group = [](TSharedRef<SWidget> W, float MinWidth) { return SNew(SBox).MinDesiredWidth(MinWidth)[ W ]; };
		return SNew(SBackgroundBlur).BlurStrength(12).Padding(0)
		[
			SNew(SBorder).Padding(0).BorderImage(Fill(FLinearColor(0, 0, 0, .70f)))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[ Rule(White(.1f)) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(40, 24))
				[
					SNew(SBox).HeightOverride(48)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[ Round([this] { if (US2CLibrarySubsystem* L = Library()) L->Restart(); }, TEXT("⏮"), MakeAttributeSP(this, &SS2CHud::HasAudio)) ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0)
						[
							SNew(SBox).WidthOverride(48).HeightOverride(48)
							[
								Hoverable(Bare(), FMargin(0), [this] { if (US2CLibrarySubsystem* L = Library()) L->PlayPause(); }, [this](TAttribute<bool> H) -> TSharedRef<SWidget>
								{
									return SNew(SBorder).Padding(0).HAlign(HAlign_Center).VAlign(VAlign_Center)
										.BorderImage_Lambda([H] { const FLinearColor C = H.Get() ? S2CUi::N200() : FLinearColor::White; return Outline(C, C, 24); })
										// text-lg: 18 px on a 28 px line
										[
											// while a file decodes, PlayFace's spinning ring (42 % of the button)
											SNew(SOverlay)
											+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
											[ SNew(SBox).Visibility_Lambda([this] { return Loading() ? EVisibility::Collapsed : EVisibility::Visible; })
												[ Line(MakeAttributeLambda([this] { return T(State().bPlaying ? TEXT("⏸") : TEXT("▶")); }), MonoPx(18, 2.6f), FLinearColor::Black, 28.f / 18.f) ] ]
											+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
											[ SNew(SS2CMark).Kind(SS2CMark::EKind::Spinner).Size(20).Color(FLinearColor::Black)
												.Visibility_Lambda([this] { return Loading() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; }) ]
										];
								})
							]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[ Round([this] { if (US2CLibrarySubsystem* L = Library()) L->Next(); }, TEXT("⏭"), MakeAttributeLambda([this] { const auto* L = Library(); return L && L->GetQueue().Num() > 1; })) ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(32, 0, 0, 0)
						[
							Group(SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().AutoWidth()[ Line(MakeAttributeLambda([this] { return FText::FromString(Clock(State().SongTimeSeconds)); }), Small, S2CUi::N300()) ]
								+ SHorizontalBox::Slot().AutoWidth().Padding(12, 0)[ Line(T(TEXT("/")), Small, Faint) ]
								+ SHorizontalBox::Slot().AutoWidth()[ Line(MakeAttributeLambda([this] { return FText::FromString(Clock(State().DurationSeconds)); }), Small, S2CUi::N300()) ], 120)
						]
						+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(32, 0, 0, 0)
						[
							SNew(SS2CLineSlider).FillFrom(Accent).FillTo(Accent).KnobColor(Accent)
							.Value_Lambda([this] { const auto S = State(); return S.DurationSeconds > 0 ? float(S.SongTimeSeconds / S.DurationSeconds) : 0.f; })
							.OnCommit_Lambda([this](float V) { const auto S = State(); if (auto* A = Audio(); A && S.DurationSeconds > 0) A->Seek(V * S.DurationSeconds); })
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(32, 0, 0, 0)
						[
							Group(SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Line(T(TEXT("DRY")), Bar, S2CUi::N500()) ]
								+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(12, 0)
								[
									SNew(SS2CLineSlider).Knob(8).FillFrom(White(.4f)).FillTo(Accent).KnobColor(Accent)
									.Value_Lambda([this] { return Wet / 100.f; })
									.OnChanged_Lambda([this](float V) { Wet = FMath::RoundToFloat(V * 100.f); if (US2CAudioSubsystem* A = Audio()) A->SetWetPercent(Wet); })
								]
								// w-16 text-right: "WET 62%" is wider than 64 px at this tracking, so it breaks at the space
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
								[
									SNew(SBox).WidthOverride(64)
									[
										SNew(SVerticalBox)
										+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)[ Line(T(TEXT("WET")), Bar, S2CUi::N500(), 1.5f, ETextJustify::Right) ]
										+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
										[ Line(MakeAttributeLambda([this] { return FText::FromString(FString::Printf(TEXT("%d%%"), int32(Wet))); }), Bar, S2CUi::N500(), 1.5f, ETextJustify::Right) ]
									]
								], 260)
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(32, 0, 0, 0)
						[
							// BottomTransport.jsx: live mode, set from the track's tags, overridable, and only in the big rooms (elsewhere
							// not shown at all); a click turns it over for this song and the sound changes in place
							SNew(SBox).Visibility_Lambda([this] { US2CAudioSubsystem* A = Audio(); return A && A->IsLiveAvailable() ? EVisibility::Visible : EVisibility::Collapsed; })
							[
								Hoverable(Bare(), FMargin(0), [this] { if (US2CAudioSubsystem* A = Audio()) A->ToggleLive(); }, [this](TAttribute<bool> H) -> TSharedRef<SWidget>
								{
									auto On = [this] { US2CAudioSubsystem* A = Audio(); return A && A->IsLiveTrack(); };
									return SNew(SBorder).Padding(FMargin(11, 5))
										.BorderImage_Lambda([On, H] { return Outline(On() ? Accent : White(H.Get() ? .4f : .2f), FLinearColor::Transparent, 4); })
										.ToolTipText(T(TEXT("Live mode (라이브 모드)")))
										// the word's own trailing space is taken back (-mr-[0.2em])
										[ Line(T(TEXT("LIVE")), MonoPx(11, 2.6f), MakeAttributeLambda([On, H] { return FSlateColor(On() ? Accent : H.Get() ? S2CUi::N300() : S2CUi::N500()); }), 1.5f, ETextJustify::Left, false, false) ];
								})
							]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(32, 0, 0, 0)
						[
							Group(SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
								[
									SNew(SBox).WidthOverride(16)
									[
										Hoverable(Bare(), FMargin(0), [this] { if (Volume > 0) { LastVolume = Volume; Volume = 0; } else Volume = LastVolume > 0 ? LastVolume : .85f; if (auto* A = Audio()) A->SetVolume(Volume); },
											[this, Bar](TAttribute<bool> H) -> TSharedRef<SWidget>
											{
												return SNew(SBox).HAlign(HAlign_Center)
													[ Line(MakeAttributeLambda([this] { return T(Volume <= 0 ? TEXT("✕") : Volume < .5f ? TEXT("◗") : TEXT("◉")); }), Bar, Pick(H, Ink, S2CUi::N500())) ];
											})
									]
								]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 0, 0)[ Line(T(TEXT("VOL")), Bar, S2CUi::N500()) ]
								+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(12, 0)
								[
									SNew(SS2CLineSlider).Knob(8).FillFrom(White(.6f)).FillTo(White(.6f)).KnobColor(White(.8f))
									.Value_Lambda([this] { return Volume; })
									.OnChanged_Lambda([this](float V) { Volume = V; if (US2CAudioSubsystem* A = Audio()) A->SetVolume(V); })
								]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
								[ SNew(SBox).WidthOverride(32).HAlign(HAlign_Right)[ Line(MakeAttributeLambda([this] { return FText::AsNumber(FMath::RoundToInt(Volume * 100)); }), Bar, S2CUi::N500(), 1.5f, ETextJustify::Right) ] ], 160)
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(32, 0, 0, 0)
						[
							// BottomTransport.jsx EXPORT FLAC: with no song it opens the file picker (App.jsx handleExport); while it
							// renders the button fills with its own progress (bg-accent/25) and reads RENDERING… n%
							Hoverable(Bare(), FMargin(0), [this]
							{
								US2CAudioSubsystem* A = Audio();
								if (!A || A->IsExporting()) return;
								if (!A->HasSong()) { if (Open != EHudPanel::Library) Toggle(EHudPanel::Library); return; }
								A->ExportFlac();
							}, [this](TAttribute<bool> H) -> TSharedRef<SWidget>
							{
								auto Busy = [this] { const US2CAudioSubsystem* A = Audio(); return A && A->IsExporting(); };
								auto Done = [this] { const US2CAudioSubsystem* A = Audio(); return A ? A->GetExportProgress() : 0.f; };
								auto Lit = [H, Busy] { return H.Get() && !Busy(); };
								return SNew(SBox).MinDesiredWidth(148)
								[
									SNew(SBorder).Padding(0)
									.BorderImage_Lambda([this, Lit] { return Outline(Accent, Lit() ? Accent : FLinearColor::Transparent, 4); })
									[
										SNew(SOverlay)
										+ SOverlay::Slot()
										[
											SNew(SHorizontalBox).Visibility_Lambda([Busy] { return Busy() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
											+ SHorizontalBox::Slot().FillWidth(MakeAttributeLambda([Done] { return FMath::Clamp(Done(), 0.f, 1.f); }))
											[ SNew(SBorder).Padding(0).BorderImage(Outline(FLinearColor::Transparent, Accent.CopyWithNewOpacity(.25f), 4)) ]
											+ SHorizontalBox::Slot().FillWidth(MakeAttributeLambda([Done] { return 1.f - FMath::Clamp(Done(), 0.f, 1.f); }))
											[ SNullWidget::NullWidget ]
										]
										+ SOverlay::Slot().HAlign(HAlign_Center).Padding(FMargin(12, 6))
										[
											Line(MakeAttributeLambda([this, Busy, Done]
											{
												return Busy() ? FText::FromString(FString::Printf(TEXT("RENDERING… %d%%"), FMath::RoundToInt(Done() * 100))) : T(TEXT("EXPORT FLAC ↗"));
											}), Mono(12), MakeAttributeLambda([this, Lit] { return FSlateColor(Lit() ? FLinearColor::Black : Accent); }), 1.5f, ETextJustify::Center)
										]
									]
								];
							})
						]
					]
				]
			]
		];
	}

	// ------------------------------------------------------------------------------------------ modal frame
	// Modals.jsx Modal: bg-black/70 backdrop-blur-sm; the box #0a0a0a with a white/15 border; a click outside closes
	TSharedRef<SWidget> Modal(EHudPanel Which, TSharedRef<SWidget> Body, float W, float H)
	{
		return SNew(SOverlay).Visibility_Lambda([this, Which] { return Open == Which ? EVisibility::Visible : EVisibility::Collapsed; })
			+ SOverlay::Slot()
			[
				SNew(SBackgroundBlur).BlurStrength(4).Padding(0)
				[ SNew(SButton).ButtonStyle(&Bare()).ContentPadding(0)
					.OnClicked_Lambda([this, Which] { Toggle(Which); return FReply::Handled(); })
					[ SNew(SBorder).Padding(0).BorderImage(Fill(FLinearColor(0, 0, 0, .70f))) ] ]
			]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[ SNew(SBox).WidthOverride(W).HeightOverride(H)
				[ SNew(SBorder).BorderImage(Outline(White(.15f), S2CUi::Panel())).Padding(1)[ Body ] ] ];
	}

	/** The modal's head: the title, a 36 px close box, a white/10 rule under it. */
	TSharedRef<SWidget> Header(const TCHAR* Title, float TitlePx, FMargin Pad)
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(Pad)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[ Line(T(Title), Light(TitlePx), FLinearColor::White) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(36).HeightOverride(36)
					[
						Hoverable(Bare(), FMargin(0), [this] { Toggle(Open); }, [](TAttribute<bool> H) -> TSharedRef<SWidget>
						{
							return SNew(SBorder).Padding(0).HAlign(HAlign_Center).VAlign(VAlign_Center)
								.BorderImage_Lambda([H] { return Outline(White(H.Get() ? .5f : .2f)); })
								[ Line(T(TEXT("✕")), S2CUi::Tight(16), Pick(H, FLinearColor::White, Dim)) ];
						})
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight()[ Rule(White(.1f)) ];
	}

	// ------------------------------------------------------------------------------------------ music library
	TArray<TSharedPtr<FLibNode>> Roots;
	TSharedPtr<STreeView<TSharedPtr<FLibNode>>> Tree;
	TArray<TSharedPtr<int32>> QueueRows, DockRows;
	TSharedPtr<SListView<TSharedPtr<int32>>> DockList;
	TArray<FS2CLibraryTrack> Draft;
	TArray<bool> Added;
	bool bDockOpen = true, bLightsOpen = false;
	int32 DraftBaseCount = 0;
	TArray<FString> DraftQueueSnapshot;

	void AddDraft(const FLibNode& Node)
	{
		for (const auto& Track : TracksOf(Node)) { Draft.Add(Track); Added.Add(true); }
		RebuildQueue();
	}

	void ApplyDraft(bool bPlay)
	{
		if (auto* L = Library())
		{
			TArray<FString> CurrentPaths;
			for (const auto& Track : L->GetQueue()) CurrentPaths.Add(Track.Path);
			if (CurrentPaths != DraftQueueSnapshot)
			{
				// Playback can advance while the draft is open. Merge new tracks into the current queue.
				TArray<FS2CLibraryTrack> NewTracks;
				for (int32 I = 0; I < Draft.Num(); ++I) if (Added[I]) NewTracks.Add(Draft[I]);
				if (bPlay) L->PlayNow(NewTracks);
				else L->Enqueue(NewTracks);
				Toggle(EHudPanel::Library);
				return;
			}
			TArray<FS2CLibraryTrack> Items;
			for (int32 I = DraftBaseCount; I < Draft.Num(); ++I) Items.Add(Draft[I]);
			if (bPlay)
			{
				const int32 FirstNew = Added.Find(true);
				if (FirstNew == INDEX_NONE) return;
				const int32 Start = FirstNew - DraftBaseCount;
				Items.RemoveAt(0, Start);
				L->ClearUpcoming();
				L->PlayNow(Items);
			}
			else L->SetUpcoming(Items);
		}
		Toggle(EHudPanel::Library);
	}

	TSharedPtr<SListView<TSharedPtr<int32>>> QueueList;
	TSharedPtr<SVerticalBox> FolderBox;
	FString Filter;

	TArray<FS2CLibraryTrack> TracksOf(const FLibNode& N) const
	{
		TArray<FS2CLibraryTrack> Out;
		if (const US2CLibrarySubsystem* L = Library())
			for (int32 I : N.Tracks) if (L->GetTracks().IsValidIndex(I)) Out.Add(L->GetTracks()[I]);
		return Out;
	}

	void RebuildTree()
	{
		Roots.Reset();
		US2CLibrarySubsystem* L = Library();
		if (L)
		{
			const TArray<FS2CLibraryTrack>& Tracks = L->GetTracks();
			TSharedPtr<FLibNode> Artist, Album;
			for (int32 I = 0; I < Tracks.Num(); ++I)
			{
				const FS2CLibraryTrack& X = Tracks[I];
				if (!Filter.IsEmpty() && !X.Title.Contains(Filter) && !X.Artist.Contains(Filter) && !X.Album.Contains(Filter) && !X.TrackArtist.Contains(Filter)) continue;
				if (!Artist || Artist->Label != X.Artist)
				{
					Artist = MakeShared<FLibNode>();
					Artist->Kind = FLibNode::Artist;
					Artist->Label = X.Artist;
					Roots.Add(Artist);
					Album.Reset();
				}
				if (!Album || Album->Label != X.Album)
				{
					Album = MakeShared<FLibNode>();
					Album->Kind = FLibNode::Album;
					Album->Label = X.Album;
					Artist->Children.Add(Album);
				}
				TSharedPtr<FLibNode> Track = MakeShared<FLibNode>();
				Track->Kind = FLibNode::Track;
				Track->Label = X.Track > 0 ? FString::Printf(TEXT("%02d   %s"), X.Track, *X.Title) : X.Title;
				Track->Detail = X.TrackArtist != X.Artist ? X.TrackArtist : FString();
				Track->Tracks.Add(I);
				Album->Children.Add(Track);
				Album->Tracks.Add(I);
				Artist->Tracks.Add(I);
			}
			for (const TSharedPtr<FLibNode>& A : Roots)
			{
				A->Detail = FString::Printf(TEXT("%d ALBUM%s · %d"), A->Children.Num(), A->Children.Num() > 1 ? TEXT("S") : TEXT(""), A->Tracks.Num());
				for (const TSharedPtr<FLibNode>& B : A->Children) B->Detail = FString::Printf(TEXT("%d TRACK%s"), B->Tracks.Num(), B->Tracks.Num() > 1 ? TEXT("S") : TEXT(""));
			}
		}
		if (Tree)
		{
			Tree->RequestTreeRefresh();
			if (!Filter.IsEmpty()) for (const TSharedPtr<FLibNode>& A : Roots) { Tree->SetItemExpansion(A, true); for (const TSharedPtr<FLibNode>& B : A->Children) Tree->SetItemExpansion(B, true); }
		}
		RebuildFolders();
	}

	void RebuildFolders()
	{
		if (!FolderBox) return;
		FolderBox->ClearChildren();
		US2CLibrarySubsystem* L = Library();
		if (!L) return;
		for (int32 I = 0; I < L->GetFolders().Num(); ++I)
		{
			FolderBox->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[ SNew(SBox).ToolTipText(FText::FromString(L->GetFolders()[I]))[ Line(FText::FromString(L->GetFolders()[I]), S2CUi::Tight(12), Ink, 1.5f, ETextJustify::Left, true) ] ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ SNew(SBox).WidthOverride(20).HeightOverride(20)
					[ Hoverable(Bare(), FMargin(0), [this, I] { if (US2CLibrarySubsystem* X = Library()) X->RemoveFolder(I); }, [](TAttribute<bool> H) -> TSharedRef<SWidget>
						{ return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)[ Line(T(TEXT("✕")), S2CUi::Tight(11), Pick(H, FLinearColor::White, Faint)) ]; }) ] ]
			];
		}
	}

	void RebuildQueue()
	{
		QueueRows.Reset();
		DockRows.Reset();
		for (int32 I = 0; I < Draft.Num(); ++I) QueueRows.Add(MakeShared<int32>(I));
		if (auto* L = Library()) for (int32 I = 0; I < L->GetQueue().Num(); ++I) DockRows.Add(MakeShared<int32>(I));
		if (DockList) DockList->RequestListRefresh();
		if (QueueList) QueueList->RequestListRefresh();
	}

	TSharedRef<ITableRow> TreeRow(TSharedPtr<FLibNode> N, const TSharedRef<STableViewBase>& Owner)
	{
		const FSlateFontInfo F = N->Kind == FLibNode::Artist ? S2CUi::Tight(14) : S2CUi::Tight(13);
		const FLinearColor C = N->Kind == FLibNode::Artist ? FLinearColor::White : N->Kind == FLibNode::Album ? Ink : S2CUi::N300();
		return SNew(STableRow<TSharedPtr<FLibNode>>, Owner).Style(&S2CUi::Row()).Padding(FMargin(0))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(12, 8))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Line(FText::FromString(N->Label), F, C, 1.5f, ETextJustify::Left, true) ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10, 0, 0, 0)[ Line(FText::FromString(N->Detail), Mono(9, 200), Faint) ]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[ SNew(SBox).WidthOverride(24).HeightOverride(24)
						[ Hoverable(S2CUi::Flat(.05f), FMargin(0), [this, N] { AddDraft(*N); }, [](TAttribute<bool> H) -> TSharedRef<SWidget>
							{ return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)[ Line(T(TEXT("+")), Mono(14, 0), Accent) ]; }) ] ]
				]
				+ SVerticalBox::Slot().AutoHeight()[ Rule(White(.06f)) ]
			];
	}

	FReply AcceptDrop(const FDragDropEvent& Event, TSharedPtr<int32> Target, bool bDraft)
	{
		const auto Op = Event.GetOperationAs<FS2CQueueDrag>();
		if (!Op || !Target || Op->bDraft != bDraft) return FReply::Unhandled();
		if (!bDraft)
		{
			if (auto* LibrarySubsystem = Library()) LibrarySubsystem->MoveTo(Op->From, *Target);
		}
		else if (Draft.IsValidIndex(Op->From) && Draft.IsValidIndex(*Target) && *Target >= DraftBaseCount && Op->From >= DraftBaseCount)
		{
			auto Moving = MoveTemp(Draft[Op->From]);
			const bool bAdded = Added[Op->From];
			Draft.RemoveAt(Op->From);
			Added.RemoveAt(Op->From);
			Draft.Insert(MoveTemp(Moving), *Target);
			Added.Insert(bAdded, *Target);
			RebuildQueue();
		}
		return FReply::Handled();
	}

	TSharedRef<STableRow<TSharedPtr<int32>>> DragRow(const TSharedRef<STableViewBase>& Owner, int32 Index, bool bDraft, bool bNow)
	{
		return SNew(SS2CQueueRow, Owner).Style(&S2CUi::Row()).Padding(FMargin(0))
			.OnDragDetected_Lambda([Index, bDraft, bNow](const FGeometry&, const FPointerEvent&)
			{
				if (bNow) return FReply::Unhandled();
				auto Op = MakeShared<FS2CQueueDrag>();
				Op->From = Index;
				Op->bDraft = bDraft;
				Op->Construct();
				return FReply::Handled().BeginDragDrop(Op);
			})
			.OnCanAcceptDrop_Lambda([bNow, bDraft](const FDragDropEvent& Event, EItemDropZone, TSharedPtr<int32>) -> TOptional<EItemDropZone>
			{
				const auto Op = Event.GetOperationAs<FS2CQueueDrag>();
				if (bNow || !Op || Op->bDraft != bDraft) return {};
				return EItemDropZone::OntoItem;
			})
			.OnAcceptDrop_Lambda([this, bDraft](const FDragDropEvent& Event, EItemDropZone, TSharedPtr<int32> Target) { return AcceptDrop(Event, Target, bDraft); });
	}

	// QueuePanel.jsx row: px-2.5 py-2, a 2 px left border, gap-2: the number (w-4), the handle, the title, a hover ✕
	TSharedRef<ITableRow> DockRow(TSharedPtr<int32> Item, const TSharedRef<STableViewBase>& Owner)
	{
		const int32 Index = *Item;
		const auto* L = Library();
		const FS2CLibraryTrack Track = L && L->GetQueue().IsValidIndex(Index) ? L->GetQueue()[Index] : FS2CLibraryTrack{};
		const bool bNow = Index == 0;
		TSharedRef<STableRow<TSharedPtr<int32>>> Row = DragRow(Owner, Index, false, bNow);
		const TWeakPtr<STableRow<TSharedPtr<int32>>> Weak = Row;
		const TAttribute<bool> H = MakeAttributeLambda([Weak] { const auto P = Weak.Pin(); return P && P->IsHovered(); });
		Row->SetContent(
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()
				[ SNew(SBox).WidthOverride(2)[ SNew(SBorder).Padding(0).BorderImage_Lambda([bNow, H] { return Fill(bNow ? Accent : H.Get() ? White(.3f) : FLinearColor::Transparent); }) ] ]
				+ SHorizontalBox::Slot().FillWidth(1)
				[
					SNew(SBorder).Padding(FMargin(10, 8)).BorderImage(Fill(FLinearColor::Transparent))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
						[ SNew(SBox).WidthOverride(16).HAlign(HAlign_Center)
							[ Line(MakeAttributeLambda([this, bNow, Index] { return bNow ? T(State().bPlaying ? TEXT("▶") : TEXT("⏸")) : FText::AsNumber(Index); }), Mono(10, 0), bNow ? Accent : Faint) ] ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
						[ SNew(SBox).Visibility(bNow ? EVisibility::Collapsed : EVisibility::Visible)[ Line(T(TEXT("⋮⋮")), Mono(11, 0), Pick(H, Dim, S2CUi::N700())) ] ]
						+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
						[ Line(FText::FromString(Track.Title), S2CUi::Tight(12), bNow ? FLinearColor::White : S2CUi::N300(), 1.5f, ETextJustify::Left, true) ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)
						[
							SNew(SBox).WidthOverride(16).HeightOverride(16)
							.Visibility_Lambda([bNow, H] { return !bNow && H.Get() ? EVisibility::Visible : bNow ? EVisibility::Collapsed : EVisibility::Hidden; })
							[ Hoverable(Bare(), FMargin(0), [this, Index] { if (auto* X = Library()) X->Remove(Index); }, [](TAttribute<bool> XH) -> TSharedRef<SWidget>
								{ return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)[ Line(T(TEXT("✕")), Mono(11, 0), Pick(XH, FLinearColor::White, Faint)) ]; }) ]
						]
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight()[ SNew(SBox).HeightOverride(1) ]);   // space-y-px
		return Row;
	}

	// Modals.jsx FilePicker row: gap-3 px-3 py-2, border-b white/6: the handle (w-4), a 36 px art cell, title / sub,
	// a NOW or NEW tag, ✕
	TSharedRef<ITableRow> DraftRow(TSharedPtr<int32> Item, const TSharedRef<STableViewBase>& Owner)
	{
		const int32 Index = *Item;
		const auto Track = Draft.IsValidIndex(Index) ? Draft[Index] : FS2CLibraryTrack{};
		const bool bNow = Index == 0 && DraftBaseCount > 0;
		const bool bNew = Added.IsValidIndex(Index) && Added[Index];
		const FString Sub = Track.TrackArtist.IsEmpty() ? Track.Artist : Track.TrackArtist;
		TSharedRef<STableRow<TSharedPtr<int32>>> Row = DragRow(Owner, Index, true, bNow);
		Row->SetContent(
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBorder).Padding(FMargin(12, 8)).BorderImage(Fill(FLinearColor::Transparent))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
					[ SNew(SBox).WidthOverride(16).HAlign(HAlign_Center)
						[ Line(T(bNow ? TEXT("") : TEXT("⋮⋮")), S2CUi::Tight(16), Faint) ] ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
					[
						SNew(SBox).WidthOverride(36).HeightOverride(36)
						[
							SNew(SOverlay)
							+ SOverlay::Slot()[ SNew(SBorder).Padding(0).BorderImage(Fill(White(.1f))) ]
							+ SOverlay::Slot()[ SNew(SImage).Image(ArtFor(Track)).Visibility(ArtFor(Track) ? EVisibility::HitTestInvisible : EVisibility::Collapsed) ]
						]
					]
					+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[ Line(FText::FromString(Track.Title), S2CUi::Tight(14), FLinearColor::White, 1.5f, ETextJustify::Left, true) ]
						+ SVerticalBox::Slot().AutoHeight()
						[ SNew(SBox).Visibility(Sub.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
							[ Line(FText::FromString(Sub), S2CUi::Tight(12), S2CUi::N500(), 1.5f, ETextJustify::Left, true) ] ]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 0, 0)
					[ SNew(SBorder).Padding(bNow ? FMargin(6, 2) : FMargin(7, 2))
						.Visibility(bNow || bNew ? EVisibility::Visible : EVisibility::Collapsed)
						.BorderImage(bNow ? Fill(Accent) : Outline(Accent))
						[ Line(T(bNow ? TEXT("NOW") : TEXT("NEW")), Mono(9, 180), bNow ? FLinearColor::Black : Accent) ] ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 0, 0)
					[
						SNew(SBox).WidthOverride(20).HeightOverride(20).Visibility(bNow ? EVisibility::Collapsed : EVisibility::Visible)
						[ Hoverable(Bare(), FMargin(0), [this, Index] { if (Draft.IsValidIndex(Index)) { Draft.RemoveAt(Index); Added.RemoveAt(Index); RebuildQueue(); } },
							[](TAttribute<bool> H) -> TSharedRef<SWidget>
							{ return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)[ Line(T(TEXT("✕")), S2CUi::Tight(11), Pick(H, FLinearColor::White, Faint)) ]; }) ]
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight()[ Rule(White(.06f)) ]);
		return Row;
	}

	// QueuePanel.jsx: bottom 128 px, right 40 px, 260 px wide; the head folds it away
	TSharedRef<SWidget> DockQueue()
	{
		return SNew(SBox).WidthOverride(260).Visibility_Lambda([this] { return DockRows.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
			[
				Hoverable(Bare(), FMargin(0), [this] { bDockOpen = !bDockOpen; }, [this](TAttribute<bool> H) -> TSharedRef<SWidget>
				{
					return SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)[ Line(MakeAttributeLambda([this] { return T(bDockOpen ? TEXT("▾") : TEXT("▸")); }), Mono(10, 300), Faint) ]
						+ SHorizontalBox::Slot().FillWidth(1)[ Line(T(TEXT("QUEUE")), Mono(10, 300), Pick(H, Ink, Dim)) ]
						+ SHorizontalBox::Slot().AutoWidth()[ Line(MakeAttributeLambda([this] { return FText::AsNumber(DockRows.Num()); }), Mono(10, 200), Faint) ];
				})
			]
			+ SVerticalBox::Slot().AutoHeight()
			[ SNew(SBox).HeightOverride_Lambda([this] { return FMath::Min(367.f, DockRows.Num() * 35.f); })   // max-h-[34vh]
				.Visibility_Lambda([this] { return bDockOpen ? EVisibility::Visible : EVisibility::Collapsed; })
				[ SAssignNew(DockList, SListView<TSharedPtr<int32>>).ListItemsSource(&DockRows)
					.ScrollBarStyle(&S2CUi::ScrollBar())
					.OnGenerateRow(this, &SS2CHud::DockRow)
					.OnMouseButtonClick_Lambda([this](TSharedPtr<int32> Row) { if (Row && *Row > 0) if (auto* X = Library()) X->JumpTo(*Row); })
					.SelectionMode(ESelectionMode::None) ] ]
		];
	}

	// LightPanel.jsx: bottom 128 px, left 40 px, 320 px wide
	TSharedRef<SWidget> LightingPanel()
	{
		static const int32 DeskOrder[] = {0, 1, 2, 3, 4, 10, 5, 6, 7, 8, 9};
		static const TCHAR* DeskKeys[] = {TEXT("1"), TEXT("2"), TEXT("3"), TEXT("4"), TEXT("5"), TEXT("6"), TEXT("7"), TEXT("8"), TEXT("9"), TEXT("0"), TEXT("-"), TEXT("=")};
		auto Enabled = MakeAttributeSP(this, &SS2CHud::Playing);
		const FSlateFontInfo Btn = Mono(10, 180);   // py-1.5 text-[10px] tracking-[0.18em] uppercase border
		TSharedRef<SGridPanel> Grid = SNew(SGridPanel).FillColumn(0, 1).FillColumn(1, 1).FillColumn(2, 1).FillColumn(3, 1);
		for (int32 I = 0; I < 12; ++I)
		{
			const int32 Part = I < 11 ? DeskOrder[I] : -2;
			Grid->AddSlot(I % 4, I / 4).Padding(FMargin(I % 4 ? 4.f : 0.f, I / 4 ? 4.f : 0.f, 0, 0))
			[
				Hoverable(Bare(), FMargin(0), [this, Part] { if (Director.IsValid()) { if (Part == -2) Director->Hit(); else Director->CallPart(Part); } },
					[this, Part, I, Btn](TAttribute<bool> H) -> TSharedRef<SWidget>
					{
						auto Held = [this, Part] { return Part >= 0 && Director.IsValid() && Director->GetCalledPart() == Part; };
						auto Now = [this, Part] { return Part >= 0 && Director.IsValid() && Director->GetCalledPart() == -1 && Playing() && Director->GetLivePart() == Part; };
						return SNew(SOverlay)
							+ SOverlay::Slot()
							[
								// (INTERLUDE is wider than its cell; Chrome lets it run over the border, Slate would cut it)
								SNew(SBorder).Padding(FMargin(-3, 7)).HAlign(HAlign_Center)
								.BorderImage_Lambda([this, Held, Now, H]
								{
									if (Held()) return Outline(Accent);
									if (Now()) return Outline(TwBorder);
									return Outline(White(H.Get() ? .3f : .1f));
								})
								[ Line(FText::FromString(Part < 0 ? TEXT("HIT") : *Parts[Part]), Btn, MakeAttributeLambda([this, Held, Now, H]
									{ return FSlateColor(Held() ? FLinearColor::White : Now() ? Ink : !Playing() ? S2CUi::N700() : H.Get() ? Ink : Dim); })) ]
							]
							+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(0, 3, 5, 0)[ Line(T(DeskKeys[I]), Mono(8, 0), Faint) ];
					}, Enabled)
			];
		}
		auto Toggle2 = [this](const TCHAR* Label, bool bPhones)
		{
			return Hoverable(Bare(), FMargin(0), [this, bPhones] { if (Director.IsValid()) Director->SetPhones(bPhones); }, [this, Label, bPhones](TAttribute<bool> H) -> TSharedRef<SWidget>
			{
				auto On = [this, bPhones] { return Director.IsValid() && Director->IsPhones() == bPhones; };
				return SNew(SBorder).Padding(FMargin(8, 4)).BorderImage_Lambda([On] { return Fill(On() ? White(.1f) : FLinearColor::Transparent); })
					[ Line(T(Label), Mono(10, 180), MakeAttributeLambda([On, H] { return FSlateColor(On() ? Accent : H.Get() ? S2CUi::N300() : S2CUi::N500()); })) ];
			});
		};
		return SNew(SBox).WidthOverride(320)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 0, 0, 8)
			[
				Hoverable(Bare(), FMargin(0), [this] { bLightsOpen = !bLightsOpen; }, [this](TAttribute<bool> H) -> TSharedRef<SWidget>
				{
					return SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)[ Line(MakeAttributeLambda([this] { return T(bLightsOpen ? TEXT("▾") : TEXT("▸")); }), Mono(10, 300), Faint) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)[ Line(T(TEXT("LIGHTING")), Mono(10, 300), Pick(H, Ink, Dim)) ]
						+ SHorizontalBox::Slot().AutoWidth()
						[ Line(MakeAttributeLambda([this] { const int32 Part = Director.IsValid() ? Director->GetCalledPart() : -1; return FText::FromString(Parts.IsValidIndex(Part) ? Parts[Part] : FString(TEXT("AUTO"))); }), Mono(10, 200), Accent) ];
				})
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).Visibility_Lambda([this] { return bLightsOpen ? EVisibility::Visible : EVisibility::Collapsed; })
				[
					SNew(SBackgroundBlur).BlurStrength(4).Padding(0)
					[
						SNew(SBorder).Padding(11).BorderImage(Outline(White(.1f), Srgb(0, .50f)))
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()[ Grid ]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 8, 0)
								[
									Hoverable(Bare(), FMargin(0), [this] { if (Director.IsValid()) Director->CallPart(-1); }, [this, Btn](TAttribute<bool> H) -> TSharedRef<SWidget>
									{
										auto Auto = [this] { return !Director.IsValid() || Director->GetCalledPart() == -1; };
										return SNew(SBorder).Padding(FMargin(1, 7)).HAlign(HAlign_Center)
											.BorderImage_Lambda([Auto, H] { return Auto() ? Outline(Accent) : Outline(White(H.Get() ? .3f : .1f)); })
											[
												SNew(SHorizontalBox)
												+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[ Line(T(TEXT("AUTO ")), Btn, MakeAttributeLambda([Auto, H] { return FSlateColor(Auto() ? FLinearColor::White : H.Get() ? Ink : Dim); }), 1.5f, ETextJustify::Left, false, false) ]
												+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(4, 0, 0, 1)[ Line(T(TEXT("`")), Mono(8, 0), Faint) ]
											];
									})
								]
								+ SHorizontalBox::Slot().AutoWidth()
								[
									SNew(SBorder).Padding(1).BorderImage(Outline(White(.1f), FLinearColor::Transparent, 4))
									[
										SNew(SHorizontalBox)
										+ SHorizontalBox::Slot().AutoWidth()[ Toggle2(TEXT("Stick"), false) ]
										+ SHorizontalBox::Slot().AutoWidth()[ Toggle2(TEXT("Flash"), true) ]
									]
								]
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
							[ SNew(SBox).Visibility_Lambda([this] { return Playing() ? EVisibility::Collapsed : EVisibility::Visible; })
								[ Line(T(TEXT("PLAY A SONG TO CALL THE PARTS")), Mono(9, 150), Faint) ] ]
						]
					]
				]
			]
		];
	}

	TSharedRef<SWidget> LibraryPanel()
	{
		TSharedRef<SButton> FolderButton = SNew(SButton).ButtonStyle(&Bare()).ContentPadding(0)
			.OnClicked_Lambda([this] { if (auto* L = Library()) L->AddFolderWithDialog(); return FReply::Handled(); });
		FolderButton->SetContent(
			SNew(SOverlay)
			+ SOverlay::Slot()
			[ SNew(SS2CFolderOutline).Visibility(EVisibility::HitTestInvisible)
				.Hovered_Lambda([Button = TWeakPtr<SButton>(FolderButton)] { const auto Pinned = Button.Pin(); return Pinned && Pinned->IsHovered(); }) ]
			+ SOverlay::Slot().Padding(FMargin(26))   // border-2 + p-6
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[ Line(T(TEXT("↓ ADD FOLDER")), Mono(10, 300), Accent) ]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 8, 0, 0)[ Line(T(TEXT("or click to choose a music folder")), Light(17), FLinearColor::White) ]
			]);
		const FSlateFontInfo BtnFont = Mono(13, 80);   // px-5 py-2.5 text-[13px] border font-mono tracking-[0.08em]
		return SNew(SVerticalBox)
			// FilePicker: px-5 py-3.5, "Add music" 20 px
			+ SVerticalBox::Slot().AutoHeight()[ Header(TEXT("Add music"), 20, FMargin(20, 14)) ]
			+ SVerticalBox::Slot().FillHeight(1)
			[
				SNew(SHorizontalBox)
				// scan folders (p-4, border-r white/10)
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SBox).WidthOverride(300)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1).Padding(16)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)[ FolderButton ]
							+ SVerticalBox::Slot().FillHeight(1)
							[ SNew(SScrollBox).ScrollBarStyle(&S2CUi::ScrollBar()) + SScrollBox::Slot()[ SAssignNew(FolderBox, SVerticalBox) ] ]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
							[
								Hoverable(Bare(), FMargin(0), [this] { if (US2CLibrarySubsystem* L = Library()) L->Rescan(); }, [](TAttribute<bool> H) -> TSharedRef<SWidget>
								{
									return SNew(SBorder).Padding(FMargin(13, 9)).BorderImage_Lambda([H] { return Outline(White(H.Get() ? .5f : .2f)); })
										[ Line(T(TEXT("RESCAN")), Mono(10, 300), Ink) ];
								})
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(STextBlock).Font(Mono(9, 150)).ColorAndOpacity(S2CUi::N500()).AutoWrapText(true).LineHeightPercentage(1.15f).Text_Lambda([this]
								{
									US2CLibrarySubsystem* L = Library();
									if (!L) return FText::GetEmpty();
									if (L->IsScanning()) return T(TEXT("SCANNING…"));
									if (L->GetFolders().IsEmpty()) return T(TEXT("ADD A FOLDER WITH FLAC / WAV FILES. IT IS KEPT FOR NEXT TIME."));
									return FText::FromString(FString::Printf(TEXT("%d TRACKS"), L->GetTracks().Num()));
								})
							]
						]
						+ SHorizontalBox::Slot().AutoWidth()[ Rule(White(.1f), true) ]
					]
				]
				// artists > albums > tracks
				+ SHorizontalBox::Slot().FillWidth(1)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1).Padding(16)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
						[
							SNew(SEditableTextBox).Style(&S2CUi::Input()).HintText(T(TEXT("Search artist, album, title"))).Font(S2CUi::Tight(13))
							.OnTextChanged_Lambda([this](const FText& Text) { Filter = Text.ToString(); RebuildTree(); })
						]
						+ SVerticalBox::Slot().FillHeight(1)
						[
							SAssignNew(Tree, STreeView<TSharedPtr<FLibNode>>)
							.TreeItemsSource(&Roots)
							.OnGenerateRow(this, &SS2CHud::TreeRow)
							.OnGetChildren_Lambda([](TSharedPtr<FLibNode> N, TArray<TSharedPtr<FLibNode>>& Out) { Out = N->Children; })
							.OnMouseButtonDoubleClick_Lambda([this](TSharedPtr<FLibNode> N)
							{
								if (N && N->Kind == FLibNode::Track) AddDraft(*N);
								else if (N && Tree) Tree->SetItemExpansion(N, !Tree->IsItemExpanded(N));
							})
							.ScrollBarStyle(&S2CUi::ScrollBar())
							.SelectionMode(ESelectionMode::Single)
						]
					]
					+ SHorizontalBox::Slot().AutoWidth()[ Rule(White(.1f), true) ]
				]
				// the running order
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SBox).WidthOverride(400)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(16, 10)[ Line(T(TEXT("RUNNING ORDER")), Mono(10, 300), S2CUi::N500()) ]
						+ SVerticalBox::Slot().FillHeight(1)
						[
							SNew(SOverlay)
							+ SOverlay::Slot()
							[
								SAssignNew(QueueList, SListView<TSharedPtr<int32>>).ListItemsSource(&QueueRows)
								.ScrollBarStyle(&S2CUi::ScrollBar())
								.OnGenerateRow(this, &SS2CHud::DraftRow).SelectionMode(ESelectionMode::None)
							]
							+ SOverlay::Slot().VAlign(VAlign_Top).Padding(16, 40)
							[ SNew(SBox).HAlign(HAlign_Center).Visibility_Lambda([this] { return QueueRows.IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
								[ Line(T(TEXT("No tracks yet")), S2CUi::Tight(14), Faint) ] ]
						]
					]
				]
			]
			// the buttons: border-t white/10, px-4 py-3, gap-2.5
			+ SVerticalBox::Slot().AutoHeight()[ Rule(White(.1f)) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(16, 12))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[ SNew(SBox).Visibility_Lambda([this] { return Added.Contains(true) ? EVisibility::Visible : EVisibility::Hidden; })
					[ Line(MakeAttributeLambda([this] { return FText::FromString(FString::Printf(TEXT("%d new"), Algo::Count(Added, true))); }), S2CUi::Tight(13), S2CUi::N500()) ] ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 10, 0)
				[
					SNew(SBox).Visibility_Lambda([this] { return DraftBaseCount > 0 && Added.Contains(true) ? EVisibility::Visible : EVisibility::Collapsed; })
					[
						Hoverable(Bare(), FMargin(0), [this] { ApplyDraft(false); }, [BtnFont](TAttribute<bool> H) -> TSharedRef<SWidget>
						{
							return SNew(SBorder).Padding(FMargin(21, 11)).BorderImage_Lambda([H] { return Outline(White(H.Get() ? .5f : .2f)); })
								[ Line(T(TEXT("Add to queue")), BtnFont, Ink) ];
						})
					]
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					Hoverable(Bare(), FMargin(0), [this] { ApplyDraft(Added.Contains(true)); }, [this](TAttribute<bool> H) -> TSharedRef<SWidget>
					{
						// primary: accent fill, black, font-semibold (Chrome takes the 500 face), hover:brightness-110
						return SNew(SBorder).Padding(FMargin(21, 11)).BorderImage_Lambda([H] { const FLinearColor C = H.Get() ? Srgb(0xFFA65A) : Accent; return Outline(C, C); })
							[ Line(MakeAttributeLambda([this] { return T(Added.Contains(true) ? (DraftBaseCount ? TEXT("Play now") : TEXT("Play")) : TEXT("Done")); }),
								S2CUi::Mono(13, .08f, 600), FLinearColor::Black) ];
					})
				]
			];
	}

	// ------------------------------------------------------------------------------------------ venue picker
	int32 SelVenue = 0, CurVenue = 0, MapFloor = 0;
	int32 SelMode = 0, CurMode = 0;   // the venue's modes in the room table's order: GENERAL, then 360 / OP
	FString BlocksFor;                 // the room whose blocks BlockOptions holds

	static TArray<const S2C::FRoom*> ModesOf(const FString& VenueId)
	{
		TArray<const S2C::FRoom*> Out;
		for (const S2C::FRoom& R : S2C::FVenueCatalog::Rooms()) if (R.VenueId == VenueId) Out.Add(&R);
		return Out;
	}
	const S2C::FVenueInfo* SelInfo() const
	{
		const auto& Vs = S2C::FVenueCatalog::Get().Venues;
		return Vs.IsValidIndex(SelVenue) ? &Vs[SelVenue] : nullptr;
	}
	/** The room the picker shows: the chosen venue in the chosen mode. */
	const S2C::FRoom* SelRoom() const
	{
		const S2C::FVenueInfo* I = SelInfo();
		if (!I) return nullptr;
		const TArray<const S2C::FRoom*> Modes = ModesOf(I->Id);
		return Modes.IsValidIndex(SelMode) ? Modes[SelMode] : nullptr;
	}
	bool SelIsCurrent() const { const S2C::FRoom* R = SelRoom(); return R && R->Map == S2C::FVenueCatalog::Current().Map; }
	const S2C::FVenueCatalog& SelCatalog() const { const S2C::FRoom* R = SelRoom(); return R ? S2C::FVenueCatalog::For(*R) : S2C::FVenueCatalog::Get(); }
	bool SelIsTheater() const { const auto* Room = SelRoom(); return Room && Room->VenueId == TEXT("theater"); }
	bool HasVenueMap() const { return VenueMap && VenueMap->HasMap(); }

	/** Another room: pause the song, open that map with the chosen seat (the director there resumes the song). */
	void TravelTo(const S2C::FRoom& Room, const FString& Seat)
	{
		APlayerController* PC = Director.IsValid() && Director->GetWorld() ? Director->GetWorld()->GetFirstPlayerController() : nullptr;
		if (!PC) return;
		// the song plays on through the change (its player outlives the map, as the web keeps playing); the new map's
		// director then swaps in that room's impulse response
		const FString Options = TEXT("S2CSeat=") + Seat;
		UE_LOG(LogTemp, Log, TEXT("Venue picker: %s (%s %s) ?%s"), *Room.MapPath(), *Room.VenueId, *Room.Mode, *Options);
		UGameplayStatics::OpenLevel(PC, FName(*Room.MapPath()), true, Options);
	}
	TSharedPtr<SS2CVenueMap> VenueMap;
	TSharedPtr<SHorizontalBox> FloorTabs;
	TArray<TSharedPtr<FOption>> BlockOptions, RowOptions, SeatOptions;
	TSharedPtr<FOption> SelBlock, SelRow, SelSeat;
	TSharedPtr<SComboBox<TSharedPtr<FOption>>> BlockCombo, RowCombo, SeatCombo;

	void FillRows(int32 KeepRow, int32 KeepSeat)
	{
		const S2C::FVenueCatalog& V = SelCatalog();
		RowOptions.Reset();
		SelRow.Reset();
		if (SelBlock)
		{
			if (const auto* Rows = V.Rows.Find(SelBlock->Text))
			{
				for (const auto& [Row, Seats] : *Rows)
				{
					TSharedPtr<FOption> O = MakeShared<FOption>(FOption{ V.RowLabel(Row), Row });
					RowOptions.Add(O);
					if (Row == KeepRow) SelRow = O;
				}
			}
		}
		if (!SelRow && RowOptions.Num()) SelRow = RowOptions[0];
		if (RowCombo) { RowCombo->RefreshOptions(); RowCombo->SetSelectedItem(SelRow); }
		FillSeats(KeepSeat);
	}

	void FillSeats(int32 Keep)
	{
		const S2C::FVenueCatalog& V = SelCatalog();
		SeatOptions.Reset();
		SelSeat.Reset();
		if (SelBlock && SelRow)
		{
			if (const auto* Rows = V.Rows.Find(SelBlock->Text))
			{
				for (const auto& [Row, Seats] : *Rows)
				{
					if (Row != SelRow->Value) continue;
					for (const S2C::FSeat& S : Seats)
					{
						TSharedPtr<FOption> O = MakeShared<FOption>(FOption{ FString::FromInt(S.Num), S.Num });
						SeatOptions.Add(O);
						if (S.Num == Keep) SelSeat = O;
					}
				}
			}
		}
		if (!SelSeat && SeatOptions.Num()) SelSeat = SeatOptions[0];
		if (SeatCombo) { SeatCombo->RefreshOptions(); SeatCombo->SetSelectedItem(SelSeat); }
	}

	void SyncSeatSelection()
	{
		const S2C::FVenueCatalog& V = SelCatalog();
		const S2C::FRoom* Room = SelRoom();
		const FString RoomMap = Room ? Room->Map : FString();
		if (BlocksFor != RoomMap)
		{
			BlockOptions.Reset();
			BlocksFor = RoomMap;
			if (VenueMap) VenueMap->SetMapKey(Room ? Room->MapKey : FString());
			if (FloorTabs)
			{
				FloorTabs->ClearChildren();
				if (HasVenueMap())
				{
					const auto& Floors = VenueMap->Floors();
					for (int32 Floor = 0; Floor < Floors.Num(); ++Floor)
						FloorTabs->AddSlot().AutoWidth()[FloorButton(Floors[Floor], Floor)];
				}
			}
		}
		if (BlockOptions.IsEmpty())
		{
			// Modals.jsx DOME_TIERS: the blocks under their floor's <optgroup>
			static const TCHAR* Tiers[][2] = { { TEXT("A"), TEXT("1F INFIELD LOWER (A)") }, { TEXT("B"), TEXT("1F INFIELD UPPER (B)") }, { TEXT("F"), TEXT("1F OUTFIELD (F)") },
				{ TEXT("G"), TEXT("1F EXCITE SEATS (G)") }, { TEXT("C"), TEXT("BALCONY (C)") }, { TEXT("S"), TEXT("SUITES (S)") }, { TEXT("D"), TEXT("2F LOWER (D)") }, { TEXT("E"), TEXT("2F UPPER (E)") } };
			if (!SelIsTheater()) BlockOptions.Add(MakeShared<FOption>(FOption{ TEXT("FOH"), 0 }));   // <option value="FOH">FOH (ARENA)</option>
			TSet<FString> Placed;
			for (const auto& Tier : Tiers)
			{
				if (!Room || !Room->MapKey.StartsWith(TEXT("dome"))) break;   // the floors' groups are the dome's
				TArray<FString> List;
				for (const FString& B : V.Blocks) if (B.StartsWith(Tier[0], ESearchCase::CaseSensitive)) List.Add(B);
				if (List.IsEmpty()) continue;
				BlockOptions.Add(MakeShared<FOption>(FOption{ Tier[1], -1 }));
				for (const FString& B : List) { BlockOptions.Add(MakeShared<FOption>(FOption{ B, 0 })); Placed.Add(B); }
			}
			for (const FString& B : V.Blocks) if (!Placed.Contains(B)) BlockOptions.Add(MakeShared<FOption>(FOption{ B, 0 }));
		}
		const bool bHere = SelIsCurrent() && Director.IsValid();
		const FString Block = bHere ? Director->SeatBlock : V.DefaultBlock;
		SelBlock.Reset();
		for (const TSharedPtr<FOption>& O : BlockOptions) if (O->Value >= 0 && O->Text == Block) SelBlock = O;
		if (!SelBlock && !BlockOptions.IsEmpty()) SelBlock = BlockOptions[0];
		if (BlockCombo) { BlockCombo->RefreshOptions(); BlockCombo->SetSelectedItem(SelBlock); }
		MapFloor = HasVenueMap() && SelBlock ? FMath::Max(0, VenueMap->FloorOf(SelBlock->Text)) : 0;
		FillRows(bHere ? Director->SeatRow : V.DefaultRow, bHere ? Director->SeatNum : V.DefaultNum);
	}

	void PickMapBlock(const FString& Block)
	{
		for (const auto& Option : BlockOptions)
		{
			if (Option->Value < 0 || Option->Text != Block) continue;
			SelBlock = Option;
			if (BlockCombo) BlockCombo->SetSelectedItem(Option);
			FillRows(SelRow ? SelRow->Value : 1, SelSeat ? SelSeat->Value : 1);
			break;
		}
	}

	bool SameSeat() const
	{
		if (!SelIsCurrent()) return false;
		if (SelBlock && SelBlock->Text == TEXT("FOH")) return AtFoh();
		return Director.IsValid() && SelBlock && SelRow && SelSeat && SelBlock->Text == Director->SeatBlock && SelRow->Value == Director->SeatRow && SelSeat->Value == Director->SeatNum;
	}

	// <select className="bg-[#0a0a0a] border border-white/20 text-white text-[12px] px-2 py-1.5">: 32 px high
	TSharedRef<SWidget> Combo(TSharedPtr<SComboBox<TSharedPtr<FOption>>>& Out, TArray<TSharedPtr<FOption>>* Source, TSharedPtr<FOption>* Selected, TFunction<void()> OnPick)
	{
		TSharedPtr<SComboBox<TSharedPtr<FOption>>>* OutPtr = &Out;
		return SNew(SBox).HeightOverride(32)
			[
				SAssignNew(Out, SComboBox<TSharedPtr<FOption>>).ComboBoxStyle(&S2CUi::Select()).OptionsSource(Source).InitiallySelectedItem(*Selected)
				.OnGenerateWidget_Lambda([](TSharedPtr<FOption> O) -> TSharedRef<SWidget>
				{
					if (O && O->Value < 0) return SNew(SBox).Padding(FMargin(0, 4, 0, 0))[ Line(FText::FromString(O->Text), MonoPx(12, 0, 500), S2CUi::N400()) ];
					const bool bFoh = O && O->Text == TEXT("FOH");
					return SNew(SBox).Padding(FMargin(!bFoh && IsGroupedOption(O) ? 12 : 0, 0, 0, 0))
						[ Line(FText::FromString(bFoh ? FString(TEXT("FOH (ARENA)")) : O ? O->Text : FString()), Mono(12, 0), FLinearColor::White) ];
				})
				.OnSelectionChanged_Lambda([Selected, OnPick, OutPtr](TSharedPtr<FOption> O, ESelectInfo::Type How)
				{
					if (!O || How == ESelectInfo::Direct) return;
					if (O->Value < 0) { if (OutPtr->IsValid()) (*OutPtr)->SetSelectedItem(*Selected); return; }   // a group label is not a choice
					*Selected = O;
					OnPick();
				})
				[
					SNew(SHorizontalBox)
					// Chrome's own select padding puts the value 4 px further in and the arrow 4 px from the border
					+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(4, 0, 0, 0)
					[ Line(MakeAttributeLambda([Selected] { return FText::FromString(!*Selected ? FString(TEXT("—")) : (*Selected)->Text == TEXT("FOH") ? FString(TEXT("FOH (ARENA)")) : (*Selected)->Text); }), Mono(12, 0), FLinearColor::White) ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, -4, 0)[ SNew(SS2CMark).Kind(SS2CMark::EKind::Chevron).Size(12).Color(FLinearColor::White) ]
				]
			];
	}
	static bool IsGroupedOption(const TSharedPtr<FOption>& O) { return O && O->Value == 0 && O->Text.Len() > 0 && FChar::IsAlpha(O->Text[0]); }

	// the facts: grid-cols-2 gap-px bg-white/10 border border-white/10; a cell #0a0a0a px-3 py-2.5
	TSharedRef<SWidget> Fact(const TCHAR* Key, TFunction<FString()> Value)
	{
		return SNew(SBorder).Padding(FMargin(12, 10)).BorderImage(Fill(S2CUi::Panel()))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[ Line(T(Key), Mono(9, 300), Faint) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[ Line(MakeAttributeLambda([Value] { return FText::FromString(Value()); }), Mono(13, 0), Ink) ]
			];
	}

	// DomeBlockMap.jsx: the floor tabs (left-2 top-2, border white/15, bg black/70, 9 px tracking 0.2em; px-2 py-1)
	TSharedRef<SWidget> FloorButton(const FString& Title, int32 Floor)
	{
		return Hoverable(Bare(), FMargin(0), [this, Title, Floor]
		{
			MapFloor = Floor;
			VenueMap->ResetZoom();
			if (SelIsTheater()) PickMapBlock(Title);
		}, [this, Title, Floor](TAttribute<bool> H) -> TSharedRef<SWidget>
		{
			return SNew(SBorder).Padding(FMargin(8, 4)).BorderImage(Fill(FLinearColor::Transparent))
				[ Line(FText::FromString(Title), Mono(9, 200), MakeAttributeLambda([this, Floor, H] { return FSlateColor(Floor == MapFloor ? FLinearColor::White : H.Get() ? Ink : S2CUi::N500()); })) ];
		});
	}

	// SeatMap: the zoom buttons (right-2 bottom-2, w-7 h-7, border white/15, bg black/70, 13 px leading-none)
	TSharedRef<SWidget> ZoomButton(const TCHAR* Glyph, TFunction<void()> Do, float Px = 13)
	{
		return SNew(SBox).WidthOverride(28).HeightOverride(28)
			[
				Hoverable(Bare(), FMargin(0), Do, [Glyph, Px](TAttribute<bool> H) -> TSharedRef<SWidget>
				{
					return SNew(SBorder).Padding(0).HAlign(HAlign_Center).VAlign(VAlign_Center).BorderImage_Lambda([H] { return Fill(H.Get() ? White(.1f) : FLinearColor::Transparent); })
						[ Line(T(Glyph), Mono(Px, 0), Pick(H, FLinearColor::White, Dim), 1.f) ];
				})
			];
	}

	// one of the picker's mode cells (py-2, 10 px tracking 0.25em): the chosen one filled, a mode the build lacks dimmed
	TSharedRef<SWidget> ModeButton(int32 Index)
	{
		auto Room = [this, Index]() -> const S2C::FRoom* { const S2C::FVenueInfo* I = SelInfo(); if (!I) return nullptr; const auto Modes = ModesOf(I->Id); return Modes.IsValidIndex(Index) ? Modes[Index] : nullptr; };
		return Hoverable(Bare(), FMargin(0), [this, Index, Room] { const S2C::FRoom* R = Room(); if (R && R->bInBuild && SelMode != Index) { SelMode = Index; SyncSeatSelection(); } },
			[this, Index, Room](TAttribute<bool> H) -> TSharedRef<SWidget>
			{
				return SNew(SBorder).Padding(FMargin(0, 8)).HAlign(HAlign_Center)
					.BorderImage_Lambda([this, Index, Room, H] { const S2C::FRoom* R = Room(); return Fill(SelMode == Index && R ? White(.1f) : H.Get() && R && R->bInBuild ? White(.05f) : FLinearColor::Transparent); })
					[ Line(MakeAttributeLambda([Room, Index] { const S2C::FRoom* R = Room(); return FText::FromString(R ? R->ModeLabel : Index ? FString(TEXT("360")) : FString(TEXT("GENERAL"))); }), Mono(10, 250),
						MakeAttributeLambda([this, Index, Room] { const S2C::FRoom* R = Room(); return FSlateColor(R && R->bInBuild ? (SelMode == Index ? FLinearColor::White : S2CUi::N300()) : S2CUi::N500() * FLinearColor(1, 1, 1, .5f)); })) ];
			});
	}

	TSharedRef<SWidget> VenuePanel()
	{
		const S2C::FVenueCatalog& V = S2C::FVenueCatalog::Get();
		TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
		for (int32 I = 0; I < V.Venues.Num(); ++I)
		{
			const S2C::FVenueInfo& Info = V.Venues[I];
			const float Headcount = FCString::Atof(*Info.Short) * (Info.Short.EndsWith(TEXT("k")) ? 1000.f : 1.f);
			const float Size = FMath::Clamp(FMath::LogX(10.f, FMath::Max(1.f, Headcount) / 100.f) / 3.f, .06f, 1.f);
			// border px-3 py-2.5: a row of the dot (w-2), the name (17 px, tracking-tight) and the count on one
			// baseline, gap-3; under it the size bar (ml-4 mt-1.5 h-[3px])
			List->AddSlot().AutoHeight().Padding(0, I ? 6.f : 0.f, 0, 0)
			[
				Hoverable(Bare(), FMargin(0), [this, I] { SelVenue = I; SelMode = I == CurVenue ? CurMode : 0; SyncSeatSelection(); }, [this, I, &Info, Size](TAttribute<bool> H) -> TSharedRef<SWidget>
				{
					return SNew(SBorder).Padding(FMargin(13, 11))
						.BorderImage_Lambda([this, I, H] { return SelVenue == I ? Outline(Accent) : Outline(White(H.Get() ? .35f : .1f)); })
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								// baselines: name 18.9 px into its 25.5 px line, the count 12.2 into 16.5, the dot 10.0 into 13.5
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0, 8.9f, 12, 0)
								[ SNew(SBox).WidthOverride(8)[ Line(T(TEXT("●")), Mono(9, 0), I == CurVenue ? Accent : FLinearColor::Transparent, 1.5f, ETextJustify::Left, false, false) ] ]
								+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Top)
								[ Line(FText::FromString(Info.Name), S2CUi::Tight(17, 400, -.025f), MakeAttributeLambda([this, I] { return FSlateColor(SelVenue == I ? FLinearColor::White : S2CUi::N300()); })) ]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(8, 6.7f, 0, 0)[ Line(FText::FromString(Info.Short), Mono(11, 0), S2CUi::N500()) ]
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(16, 6, 0, 0)
							[
								SNew(SBox).HeightOverride(3)
								[
									SNew(SOverlay)
									+ SOverlay::Slot()[ SNew(SBorder).Padding(0).BorderImage(Fill(White(.06f))) ]
									+ SOverlay::Slot().HAlign(HAlign_Left)
									[ SNew(SBox).WidthOverride(218 * Size)[ SNew(SBorder).Padding(0).BorderImage_Lambda([this, I] { return Fill(SelVenue == I ? Accent : White(.25f)); }) ] ]
								]
							]
						];
				})
			];
		}
		auto Cur = [this]() -> const S2C::FVenueInfo* { return SelInfo(); };
		auto Avail = [this] { const S2C::FRoom* R = SelRoom(); return R && R->bInBuild; };
		auto Shown = [Avail] { return Avail() ? EVisibility::Visible : EVisibility::Collapsed; };
		auto PlanShown = [this, Avail] { return Avail() && HasVenueMap() ? EVisibility::Visible : EVisibility::Collapsed; };
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[ Header(TEXT("Choose a venue"), 26, FMargin(32, 20)) ]
			+ SVerticalBox::Slot().FillHeight(1).Padding(FMargin(32))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[ SNew(SBox).WidthOverride(260)[ SNew(SScrollBox).ScrollBarStyle(&S2CUi::ScrollBar()) + SScrollBox::Slot()[ List ] ] ]
				// the plan: the name (28 px leading-none), gap-y-3, then 3:4 at 460 px
				+ SHorizontalBox::Slot().AutoWidth().Padding(28, 0, 0, 0)
				[
					SNew(SBox).WidthOverride(345)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
						[ Line(MakeAttributeLambda([Cur] { const auto* I = Cur(); return FText::FromString(I ? I->Name : FString()); }), Light(28, -.025f), FLinearColor::White, 1.f) ]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SBox).HeightOverride(460)
							[
								SNew(SBorder).Padding(1).BorderImage(Outline(White(.1f), FLinearColor::Black))
								[
									SNew(SOverlay)
									+ SOverlay::Slot()
									[ SAssignNew(VenueMap, SS2CVenueMap)
										.Visibility_Lambda([this, Avail] { return Avail() && HasVenueMap() ? EVisibility::Visible : EVisibility::Hidden; })
										.Selected_Lambda([this] { return SelBlock ? SelBlock->Text : FString(); })
										.Floor_Lambda([this] { return MapFloor; })
										.Seat_Lambda([this]
										{
											if (SelBlock && SelRow && SelSeat)
												if (const auto* Seat = SelCatalog().Find(SelBlock->Text, SelRow->Value, SelSeat->Value))
													return FVector2D(Seat->Web.X, Seat->Web.Z);
											return FVector2D(std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN());
										})
										.IsBlockSelectable_Lambda([this](const FString& Block) { return SelCatalog().Rows.Contains(Block); })
										.OnPick_Lambda([this](const FString& Block) { PickMapBlock(Block); })
										.OnPickSeat_Lambda([this](const FString& Block, const FString& Row, int32 Num)
										{
											PickMapBlock(Block);
											for (const auto& Option : RowOptions)
											{
												if (Option->Text != Row) continue;
												SelRow = Option;
												if (RowCombo) RowCombo->SetSelectedItem(Option);
												FillSeats(Num);
												break;
											}
										}) ]
									+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(8)
									[
										SNew(SBorder).Padding(1).BorderImage(Outline(White(.15f), Srgb(0, .7f))).Visibility_Lambda(PlanShown)
										[
											SAssignNew(FloorTabs, SHorizontalBox)
										]
									]
									// the block under the pointer (left-2 bottom-2, 10 px tracking 0.15em neutral-300)
									+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(8)
									[
										SNew(SBorder).Padding(FMargin(9, 5)).BorderImage(Outline(White(.15f), Srgb(0, .7f)))
										.Visibility_Lambda([this, Avail] { return Avail() && HasVenueMap() && !VenueMap->GetHover().IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
										[ Line(MakeAttributeLambda([this] { return FText::FromString(VenueMap ? VenueMap->GetHover() : FString()); }), Mono(10, 150), S2CUi::N300()) ]
									]
									+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(8)
									[
										SNew(SBorder).Padding(1).BorderImage(Outline(White(.15f), Srgb(0, .7f))).Visibility_Lambda(PlanShown)
										[
											SNew(SVerticalBox)
											+ SVerticalBox::Slot().AutoHeight()[ ZoomButton(TEXT("+"), [this] { VenueMap->ZoomCentre(1.6f); }) ]
											+ SVerticalBox::Slot().AutoHeight()[ Rule(White(.15f)) ]
											+ SVerticalBox::Slot().AutoHeight()[ ZoomButton(TEXT("−"), [this] { VenueMap->ZoomCentre(1.f / 1.6f); }) ]
											+ SVerticalBox::Slot().AutoHeight()
											[ SNew(SVerticalBox).Visibility_Lambda([this] { return VenueMap && VenueMap->GetZoom() > 1.f ? EVisibility::Visible : EVisibility::Collapsed; })
												+ SVerticalBox::Slot().AutoHeight()[ Rule(White(.15f)) ]
												+ SVerticalBox::Slot().AutoHeight()[ ZoomButton(TEXT("1:1"), [this] { VenueMap->ResetZoom(); }, 10) ] ]
										]
									]
								]
							]
						]
					]
				]
				// what the room is (minmax(240px, 1fr)), gap-x-7
				+ SHorizontalBox::Slot().FillWidth(1).Padding(FMargin(28, 0, 0, 0))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
					[ Line(MakeAttributeLambda([Cur] { const auto* I = Cur(); return FText::FromString(I ? I->Type.ToUpper() : FString()); }), Mono(10, 300), S2CUi::N500()) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
					[ Line(MakeAttributeLambda([Cur] { const auto* I = Cur(); return FText::FromString(I ? I->Capacity : FString()); }), Mono(11, 0), Dim) ]
					// GENERAL / 360 (mt-4 grid-cols-2 border white/15; py-2 10 px tracking 0.25em)
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 16, 0, 0)
					[
						SNew(SBorder).Padding(1).BorderImage(Outline(White(.15f)))
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1)[ ModeButton(0) ]
							+ SHorizontalBox::Slot().FillWidth(1)[ ModeButton(1) ]
						]
					]
					// the seat (mt-4 border white/15 bg-white/[0.02] p-3)
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 16, 0, 0)
					[
						SNew(SBorder).BorderImage(Outline(White(.15f), White(.02f))).Padding(FMargin(13)).Visibility_Lambda(Shown)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[ Line(MakeAttributeLambda([this] { return T(SelIsTheater() ? TEXT("SEAT · FLOOR / ROW / NO.") : TEXT("SEAT · BLOCK / ROW / NO.")); }), Mono(9, 200), Dim) ]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
								[ Line(MakeAttributeLambda([this] { return FText::FromString(SelBlock && SelRow && SelSeat ? FString::Printf(TEXT("%s · ROW %s · SEAT %d"), *SelBlock->Text, *SelRow->Text, SelSeat->Value)
									: SelBlock && SelBlock->Text == TEXT("FOH") ? FString(TEXT("FOH · ARENA")) : FString()); }), Mono(11, 0), Accent) ]
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 8, 0)
								[ SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)[ Line(MakeAttributeLambda([this] { return T(SelIsTheater() ? TEXT("FLOOR") : TEXT("BLOCK")); }), Mono(9, 200), S2CUi::N500()) ]
								  + SVerticalBox::Slot().AutoHeight()[ Combo(BlockCombo, &BlockOptions, &SelBlock, [this] { if (HasVenueMap()) MapFloor = FMath::Max(0, VenueMap->FloorOf(SelBlock->Text)); FillRows(SelRow ? SelRow->Value : 1, SelSeat ? SelSeat->Value : 1); }) ] ]
								+ SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 8, 0)
								[ SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)[ Line(T(TEXT("ROW")), Mono(9, 200), S2CUi::N500()) ]
								  + SVerticalBox::Slot().AutoHeight()
								  [ SNew(SBorder).Padding(0).BorderImage(Fill(FLinearColor::Transparent)).ColorAndOpacity_Lambda([this] { return FLinearColor(1, 1, 1, RowOptions.IsEmpty() ? .4f : 1.f); })   // disabled:opacity-40
									[ Combo(RowCombo, &RowOptions, &SelRow, [this] { FillSeats(SelSeat ? SelSeat->Value : 1); }) ] ] ]
								+ SHorizontalBox::Slot().FillWidth(1)
								[ SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)[ Line(T(TEXT("SEAT")), Mono(9, 200), S2CUi::N500()) ]
								  + SVerticalBox::Slot().AutoHeight()
								  [ SNew(SBorder).Padding(0).BorderImage(Fill(FLinearColor::Transparent)).ColorAndOpacity_Lambda([this] { return FLinearColor(1, 1, 1, SeatOptions.IsEmpty() ? .4f : 1.f); })
									[ Combo(SeatCombo, &SeatOptions, &SelSeat, [] {}) ] ] ]
							]
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 16, 0, 0)
					[
						SNew(SBorder).Padding(1).BorderImage(Fill(White(.1f)))
						[
							SNew(SGridPanel).FillColumn(0, 1).FillColumn(1, 1)
							+ SGridPanel::Slot(0, 0)[ Fact(TEXT("RT60"), [Cur] { const auto* I = Cur(); return I ? I->Rt60 : FString(); }) ]
							+ SGridPanel::Slot(1, 0).Padding(1, 0, 0, 0)[ Fact(TEXT("DISTANCE"), [Cur] { const auto* I = Cur(); return I ? I->Distance : FString(); }) ]
							+ SGridPanel::Slot(0, 1).Padding(0, 1, 0, 0)[ Fact(TEXT("FIRST REFL."), [Cur] { const auto* I = Cur(); return I ? I->FirstReflection : FString(); }) ]
							+ SGridPanel::Slot(1, 1).Padding(1, 1, 0, 0)[ Fact(TEXT("FLOOR"), [Cur] { const auto* I = Cur(); return I && !I->Floor.IsEmpty() ? I->Floor : FString(TEXT("-")); }) ]
						]
					]
					+ SVerticalBox::Slot().FillHeight(1)[ SNew(SSpacer) ]
					// mt-auto w-full py-3 text-[11px] tracking-[0.25em] border
					+ SVerticalBox::Slot().AutoHeight()
					[
						Hoverable(Bare(), FMargin(0), [this]
						{
							const S2C::FRoom* Room = SelRoom();
							if (Room && Room->bInBuild && !SelIsCurrent())
							{
								const bool bFoh = !SelBlock || SelBlock->Text == TEXT("FOH") || !SelRow || !SelSeat;
								TravelTo(*Room, bFoh ? FString(TEXT("FOH")) : FString::Printf(TEXT("%s-%d-%d"), *SelBlock->Text, SelRow->Value, SelSeat->Value));
							}
							else if (Director.IsValid() && SelBlock && SelBlock->Text == TEXT("FOH")) { if (!SameSeat()) Director->MoveToFoh(); }
							else if (Director.IsValid() && SelBlock && SelRow && SelSeat && !SameSeat()) Director->MoveToSeat(SelBlock->Text, SelRow->Value, SelSeat->Value);
							Open = EHudPanel::None;
						}, [this, Avail](TAttribute<bool> H) -> TSharedRef<SWidget>
						{
							auto Go = [this, Avail] { return Avail() && !SameSeat(); };
							return SNew(SBorder).HAlign(HAlign_Center).Padding(FMargin(1, 13))
								.BorderImage_Lambda([Go, H] { if (Go()) { const FLinearColor C = H.Get() ? Srgb(0xFFA65A) : Accent; return Outline(C, C); } return Outline(White(H.Get() ? .5f : .2f), S2CUi::Panel()); })
								[ Line(MakeAttributeLambda([this, Avail] { return T(!Avail() ? TEXT("NOT IN UE YET") : SameSeat() ? TEXT("STAY") : TEXT("ENTER →")); }), Mono(11, 250),
									MakeAttributeLambda([Go, H] { return FSlateColor(Go() ? FLinearColor::Black : H.Get() ? FLinearColor::White : Dim); })) ];
						}, MakeAttributeLambda(Avail))
					]
				]
			];
	}

	// ------------------------------------------------------------------------------------------ help
	// SoundInfo.jsx: 400 px, bg #0a0a0a/95, border white/15, backdrop-blur-md, p-5
	TSharedRef<SWidget> HelpPanel()
	{
		const S2C::FVenueInfo* Dome = nullptr;
		for (const auto& Venue : S2C::FVenueCatalog::Get().Venues) if (Venue.Id == S2C::FVenueCatalog::Current().VenueId) Dome = &Venue;
		const FString Type = Dome ? Dome->Type.ToUpper() : FString(TEXT("DOME"));
		const FString Params = Dome ? FString::Printf(TEXT("RT60 %s · DISTANCE %s · FIRST REFL. %s"), *Dome->Rt60, *Dome->Distance, *Dome->FirstReflection) : FString();
		// the keys, as the UE app reads them (S2CShowDirector HandleKeys)
		const TCHAR* Keys[][2] = {
			{ TEXT("SPACE"), TEXT("play / pause") }, { TEXT("← →"), TEXT("5 s back / forward") }, { TEXT("O"), TEXT("open the music library") },
			{ TEXT("V"), TEXT("choose a venue") }, { TEXT("W A S D"), TEXT("walk · drag to look") }, { TEXT("SHIFT"), TEXT("run") },
			{ TEXT("N"), TEXT("next track") }, { TEXT("L"), TEXT("light sticks / phone lights") },
			{ TEXT("1 – 9 · 0 · -"), TEXT("call a part of the song") }, { TEXT("="), TEXT("hit: blinders, strobes, the heads in white") },
			{ TEXT("`"), TEXT("hand the lights back to the song") } };
		const FSlateFontInfo KeyFont = MonoPx(11.5f, 0);
		TSharedRef<SGridPanel> Grid = SNew(SGridPanel).FillColumn(1, 1);
		for (int32 I = 0; I < UE_ARRAY_COUNT(Keys); ++I)
		{
			Grid->AddSlot(0, I).Padding(0, I ? 6.f : 0.f, 16, 0)[ Line(FText::FromString(FString::Printf(TEXT("[%s]"), Keys[I][0])), KeyFont, Ink) ];
			Grid->AddSlot(1, I).Padding(0, I ? 6.f : 0.f, 0, 0)[ Line(T(Keys[I][1]), KeyFont, S2CUi::N500()) ];
		}
		return SNew(SBackgroundBlur).BlurStrength(12).Padding(0)
		[
			SNew(SBorder).Padding(21).BorderImage(Outline(White(.15f), Srgb(0x0A0A0A, .95f)))
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 40, 4)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(0, 0, 12, 1)[ Line(T(TEXT("SOUND")), Mono(10, 300), S2CUi::N500()) ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[ Line(FText::FromString(Type), Mono(11, 150), Accent) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 16)
					[
						SNew(SBorder).Padding(FMargin(13, 9)).BorderImage(Outline(White(.1f)))
						[ SNew(STextBlock).Text(FText::FromString(Params)).Font(Mono(10, 80)).ColorAndOpacity(S2CUi::N500()).AutoWrapText(true).LineHeightPercentage(1.23f) ]
					]
					+ SVerticalBox::Slot().AutoHeight()[ Rule(White(.1f)) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 8)[ Line(T(TEXT("KEYBOARD SHORTCUTS")), Mono(10, 300), Faint) ]
					+ SVerticalBox::Slot().AutoHeight()[ Grid ]
				]
				+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(0, -8, -8, 0)
				[
					SNew(SBox).WidthOverride(28).HeightOverride(28)
					[
						Hoverable(Bare(), FMargin(0), [this] { Toggle(EHudPanel::Help); }, [](TAttribute<bool> H) -> TSharedRef<SWidget>
						{
							return SNew(SBorder).Padding(0).HAlign(HAlign_Center).VAlign(VAlign_Center).BorderImage_Lambda([H] { return Outline(White(H.Get() ? .5f : .15f)); })
								[ Line(T(TEXT("✕")), Mono(12, 0), Pick(H, FLinearColor::White, S2CUi::N500())) ];
						})
					]
				]
			]
		];
	}
};

TSharedPtr<SS2CHud> S2C::CreateHud(AS2CShowDirector* Director)
{
	if (!GEngine || !GEngine->GameViewport || !Director) return nullptr;
	// Backtick belongs to the lighting desk in the packaged app.
	if (FPlatformProperties::RequiresCookedData()) GetMutableDefault<UInputSettings>()->ConsoleKeys.Remove(EKeys::Tilde);
	TSharedRef<SS2CHud> Hud = SNew(SS2CHud).Director(Director);
	GEngine->GameViewport->AddViewportWidgetContent(Hud, 10);
	if (APlayerController* PC = Director->GetWorld()->GetFirstPlayerController())
	{
		PC->bShowMouseCursor = true;
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(Mode);
	}
	return Hud;
}

void S2C::DestroyHud(const TSharedPtr<SS2CHud>& Hud)
{
	if (Hud && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Hud.ToSharedRef());
}

void S2C::ToggleHudPanel(const TSharedPtr<SS2CHud>& Hud, EHudPanel Panel)
{
	if (Hud) Hud->Toggle(Panel);
}

S2C::EHudPanel S2C::OpenHudPanel(const TSharedPtr<SS2CHud>& Hud)
{
	return Hud ? Hud->GetOpen() : EHudPanel::None;
}
