#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/WRLNoWarnings.h"

#include <d2d1_1.h>
#include <dwrite_1.h>
#include <wincodec.h>

// what changes from frame to frame
struct LauncherViewState
{
	std::span<const float> hover; // 0..1 of each card
	std::span<const float> press;
	float scroll = 0.0f;
	const wchar_t* argument = nullptr; // of the highlighted card, nullptr without one
	std::wstring_view status; // an error, which takes the place of the command
};

// layout and drawing of the launcher. All positions are in device independent pixels
class LauncherView
{
public:
	LauncherView();
	LauncherView(const LauncherView&) = delete;
	~LauncherView() = default;

public:
	LauncherView& operator=(const LauncherView&) = delete;

public: // layout
	void Resize(unsigned int pixelWidth, unsigned int pixelHeight, unsigned int dpi);

	// index of the card at that point of the window
	std::optional<size_t> HitTest(float x, float y, float scroll) const;
	size_t GetColumnCount() const;
	float GetMaxScroll() const;
	// of a window of that width, at which all cards are visible
	float GetFittingHeight(float width) const;
	// scroll position, closest to the given one, at which the whole card is visible
	float GetScrollToShow(size_t index, float scroll) const;

public: // drawing
	// false when the device was lost and the frame has to be drawn again
	bool Draw(HWND window, const LauncherViewState& state);

private:
	struct Card
	{
		Microsoft::WRL::ComPtr<IWICBitmap> pImage; // empty without an image which can be read
		Microsoft::WRL::ComPtr<ID2D1BitmapBrush1> pImageBrush; // of the device
	};

	// COM is needed for WIC. The first member, so that it is closed after everything else
	struct ComLibrary
	{
		ComLibrary();
		ComLibrary(const ComLibrary&) = delete;
		~ComLibrary();

		ComLibrary& operator=(const ComLibrary&) = delete;
	};

private: // resources
	void CreateTextFormats();
	Microsoft::WRL::ComPtr<IDWriteTextFormat> CreateTextFormat(const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight, bool isWrapped = false);
	const wchar_t* ChooseFontFamily(const wchar_t* preferred, const wchar_t* fallback) const;
	void LoadImages();
	void LoadAdapterName();
	void CreateDeviceResources(HWND window);
	void DiscardDeviceResources();

private: // parts of the window
	D2D1_RECT_F GetCardRect(size_t index) const; // without scrolling
	float GetViewportHeight() const;
	float SnapToPixel(float value) const;

	void DrawBackground();
	void DrawHeader();
	void DrawCards(const LauncherViewState& state);
	void DrawCard(size_t index, float hover, float press, float scroll);
	void DrawImage(size_t index, const D2D1_RECT_F& rect, float zoom);
	void DrawNetworkIllustration(const D2D1_RECT_F& rect);
	void DrawScrollbar(float scroll);
	void DrawFooter(const LauncherViewState& state);

private: // shapes
	void SetColor(unsigned int color, float alpha = 1.0f);
	void FillRounded(const D2D1_RECT_F& rect, float radius, unsigned int color, float alpha = 1.0f);
	void DrawLabel(std::wstring_view text, IDWriteTextFormat* format, const D2D1_RECT_F& rect, unsigned int color,
		DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING);
	Microsoft::WRL::ComPtr<IDWriteTextLayout> CreateTextLayout(std::wstring_view text, IDWriteTextFormat* format, float width, float height);
	Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> CreateGradientStops(std::span<const D2D1_GRADIENT_STOP> stops);

private:
	ComLibrary m_comLibrary;

	// independent of the device
	Microsoft::WRL::ComPtr<ID2D1Factory1> pFactory;
	Microsoft::WRL::ComPtr<IDWriteFactory> pWriteFactory;
	Microsoft::WRL::ComPtr<IWICImagingFactory> pImagingFactory;
	Microsoft::WRL::ComPtr<ID2D1StrokeStyle> pDashedStroke;

	Microsoft::WRL::ComPtr<IDWriteTextFormat> pTitleFormat;
	Microsoft::WRL::ComPtr<IDWriteTextFormat> pSubtitleFormat;
	Microsoft::WRL::ComPtr<IDWriteTextFormat> pCardTitleFormat;
	Microsoft::WRL::ComPtr<IDWriteTextFormat> pDescriptionFormat;
	Microsoft::WRL::ComPtr<IDWriteTextFormat> pSmallFormat;
	Microsoft::WRL::ComPtr<IDWriteTextFormat> pCommandFormat;

	// of the device
	Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> pTarget;
	Microsoft::WRL::ComPtr<ID2D1DeviceContext> pContext; // the same target
	Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> pBrush; // recolored for each use

	std::vector<Card> m_cards;
	std::wstring m_adapterName;

	// layout
	unsigned int m_pixelWidth = 0;
	unsigned int m_pixelHeight = 0;
	float m_dpi = 96.0f;
	float m_width = 0.0f;
	float m_height = 0.0f;
	float m_contentLeft = 0.0f;
	float m_contentWidth = 0.0f;
	float m_cardWidth = 0.0f;
	float m_cardHeight = 0.0f;
	size_t m_columns = 1;
};
