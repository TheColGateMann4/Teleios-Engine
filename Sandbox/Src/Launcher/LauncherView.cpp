#include "LauncherView.h"

#include "LauncherSamples.h"
#include "Macros/ErrorMacros.h"

#include <dxgi.h>
#include <algorithm>
#include <format>

using Microsoft::WRL::ComPtr;

namespace
{
	// 0xRRGGBB
	constexpr unsigned int backgroundColor = 0x0E1015;
	constexpr unsigned int cardColor = 0x171A21;
	constexpr unsigned int cardHoverColor = 0x1C202A;
	constexpr unsigned int borderColor = 0x2C3240;
	constexpr unsigned int textColor = 0xE9ECF2;
	constexpr unsigned int mutedColor = 0x8D95A5;
	constexpr unsigned int accentColor = 0xFF7A2F;
	constexpr unsigned int errorColor = 0xFF6B5E;

	// in device independent pixels
	constexpr float margin = 32.0f;
	constexpr float gap = 20.0f;
	constexpr float maxContentWidth = 1600.0f;
	constexpr float minCardWidth = 260.0f;
	constexpr size_t maxColumns = 5;
	constexpr float headerHeight = 92.0f;
	constexpr float footerHeight = 52.0f;
	constexpr float gridTop = 12.0f; // room for the lifted cards of the first row
	constexpr float gridBottom = gap; // the last row ends as far above the footer as rows are apart
	constexpr float cardTextHeight = 88.0f;
	constexpr float cardRadius = 12.0f;
	constexpr float cardPadding = 14.0f;

	struct Grid
	{
		float contentWidth = 0.0f;
		size_t columns = 1;
		float cardWidth = 0.0f;
	};

	Grid GetGrid(float windowWidth)
	{
		Grid grid;
		grid.contentWidth = std::clamp(windowWidth - 2.0f * margin, minCardWidth, maxContentWidth);
		grid.columns = std::clamp(size_t((grid.contentWidth + gap) / (minCardWidth + gap)), size_t(1), maxColumns);
		grid.cardWidth = (grid.contentWidth - float(grid.columns - 1) * gap) / float(grid.columns);

		return grid;
	}

	// of all rows with the room above and below them
	float GetGridHeight(size_t cardCount, size_t columns, float cardHeight)
	{
		const size_t rows = (cardCount + columns - 1) / columns;

		return gridTop + float(rows) * cardHeight + float(rows - 1) * gap + gridBottom;
	}

	D2D1_RECT_F Offset(const D2D1_RECT_F& rect, float x, float y)
	{
		return { rect.left + x, rect.top + y, rect.right + x, rect.bottom + y };
	}

	D2D1_RECT_F Inflate(const D2D1_RECT_F& rect, float amount)
	{
		return { rect.left - amount, rect.top - amount, rect.right + amount, rect.bottom + amount };
	}

	float Smooth(float value)
	{
		return value * value * (3.0f - 2.0f * value);
	}

	unsigned int Mix(unsigned int from, unsigned int to, float amount)
	{
		unsigned int result = 0;

		for (unsigned int shift = 0; shift <= 16; shift += 8)
		{
			const float a = float((from >> shift) & 0xFF);
			const float b = float((to >> shift) & 0xFF);

			result |= unsigned int(a + (b - a) * amount + 0.5f) << shift;
		}

		return result;
	}

	// empty when the resource or its content is missing or broken, the card shows a gradient then
	ComPtr<IWICBitmap> DecodeImage(IWICImagingFactory& factory, int resourceId)
	{
		const HMODULE module = GetModuleHandleW(nullptr);
		const HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(resourceId), MAKEINTRESOURCEW(10)); // RT_RCDATA

		if (resource == nullptr)
			return nullptr;

		const HGLOBAL loaded = LoadResource(module, resource);
		void* const data = loaded != nullptr ? LockResource(loaded) : nullptr;

		if (data == nullptr)
			return nullptr;

		ComPtr<IWICStream> pStream;
		ComPtr<IWICBitmapDecoder> pDecoder;
		ComPtr<IWICBitmapFrameDecode> pFrame;
		ComPtr<IWICFormatConverter> pConverter;
		ComPtr<IWICBitmap> pBitmap;

		if (FAILED(factory.CreateStream(&pStream))
			|| FAILED(pStream->InitializeFromMemory(static_cast<BYTE*>(data), SizeofResource(module, resource)))
			|| FAILED(factory.CreateDecoderFromStream(pStream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &pDecoder))
			|| FAILED(pDecoder->GetFrame(0, &pFrame))
			|| FAILED(factory.CreateFormatConverter(&pConverter))
			|| FAILED(pConverter->Initialize(pFrame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))
			// decoded once, here, and not again for every device
			|| FAILED(factory.CreateBitmapFromSource(pConverter.Get(), WICBitmapCacheOnLoad, &pBitmap)))
			return nullptr;

		return pBitmap;
	}
}

LauncherView::ComLibrary::ComLibrary()
{
	HRESULT hr;

	hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

	if (FAILED(hr))
	{
		THROW_ERROR_NO_MSGS(hr);
	}
}

LauncherView::ComLibrary::~ComLibrary()
{
	CoUninitialize();
}

LauncherView::LauncherView()
	:
	m_cards(GetLauncherSamples().size())
{
	HRESULT hr;

	THROW_ERROR_NO_MSGS(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, pFactory.GetAddressOf()));
	THROW_ERROR_NO_MSGS(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(pWriteFactory.GetAddressOf())));
	THROW_ERROR_NO_MSGS(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pImagingFactory)));

	// of the links between peers in the network illustration
	THROW_ERROR_NO_MSGS(pFactory->CreateStrokeStyle(
		D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_MITER, 10.0f, D2D1_DASH_STYLE_DASH),
		nullptr, 0, &pDashedStroke));

	CreateTextFormats();
	LoadImages();
	LoadAdapterName();
}

void LauncherView::Resize(unsigned int pixelWidth, unsigned int pixelHeight, unsigned int dpi)
{
	m_pixelWidth = pixelWidth;
	m_pixelHeight = pixelHeight;
	m_dpi = float(dpi);
	m_width = float(pixelWidth) * 96.0f / m_dpi;
	m_height = float(pixelHeight) * 96.0f / m_dpi;

	const Grid grid = GetGrid(m_width);

	m_contentWidth = grid.contentWidth;
	m_contentLeft = SnapToPixel((m_width - m_contentWidth) / 2.0f);
	m_columns = grid.columns;
	m_cardWidth = grid.cardWidth;
	m_cardHeight = SnapToPixel(m_cardWidth * 9.0f / 16.0f) + cardTextHeight;

	// a failure is permanent until the device is created again
	if (pTarget != nullptr)
	{
		if (FAILED(pTarget->Resize(D2D1::SizeU(pixelWidth, pixelHeight))))
			DiscardDeviceResources();
		else
			pContext->SetDpi(m_dpi, m_dpi);
	}
}

std::optional<size_t> LauncherView::HitTest(float x, float y, float scroll) const
{
	if (y < headerHeight || y >= m_height - footerHeight)
		return std::nullopt;

	for (size_t i = 0; i < m_cards.size(); i++)
	{
		const D2D1_RECT_F rect = Offset(GetCardRect(i), 0.0f, -scroll);

		if (x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom)
			return i;
	}

	return std::nullopt;
}

size_t LauncherView::GetColumnCount() const
{
	return m_columns;
}

float LauncherView::GetMaxScroll() const
{
	const float overflow = GetGridHeight(m_cards.size(), m_columns, m_cardHeight) - GetViewportHeight();

	// less than that is left over by rounding to pixels
	return overflow < 1.0f ? 0.0f : overflow;
}

float LauncherView::GetFittingHeight(float width) const
{
	const Grid grid = GetGrid(width);
	const float cardHeight = std::round(grid.cardWidth * 9.0f / 16.0f) + cardTextHeight;

	return headerHeight + GetGridHeight(m_cards.size(), grid.columns, cardHeight) + footerHeight;
}

float LauncherView::GetScrollToShow(size_t index, float scroll) const
{
	const D2D1_RECT_F rect = GetCardRect(index);
	const float highest = rect.top - headerHeight - gridTop;
	const float lowest = rect.bottom + gridBottom - (m_height - footerHeight);

	// the top of the card wins when it doesn't fit
	return std::clamp((std::min)((std::max)(scroll, lowest), highest), 0.0f, GetMaxScroll());
}

bool LauncherView::Draw(HWND window, const LauncherViewState& state)
{
	if (m_pixelWidth == 0 || m_pixelHeight == 0)
		return true;

	if (pTarget == nullptr)
		CreateDeviceResources(window);

	pContext->BeginDraw();
	pContext->SetTransform(D2D1::Matrix3x2F::Identity());

	DrawBackground();
	DrawHeader();
	DrawCards(state);
	DrawScrollbar(state.scroll);
	DrawFooter(state);

	const HRESULT result = pContext->EndDraw();

	if (result == D2DERR_RECREATE_TARGET)
	{
		DiscardDeviceResources();
		return false;
	}

	HRESULT hr;

	THROW_ERROR_NO_MSGS(result);

	return true;
}

void LauncherView::CreateTextFormats()
{
	const wchar_t* const display = ChooseFontFamily(L"Segoe UI Variable Display", L"Segoe UI");
	const wchar_t* const text = ChooseFontFamily(L"Segoe UI Variable Text", L"Segoe UI");
	const wchar_t* const mono = ChooseFontFamily(L"Cascadia Mono", L"Consolas");

	pTitleFormat = CreateTextFormat(display, 30.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
	pSubtitleFormat = CreateTextFormat(text, 14.0f, DWRITE_FONT_WEIGHT_NORMAL);
	pCardTitleFormat = CreateTextFormat(display, 16.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
	pDescriptionFormat = CreateTextFormat(text, 12.5f, DWRITE_FONT_WEIGHT_NORMAL, true);
	pSmallFormat = CreateTextFormat(text, 12.0f, DWRITE_FONT_WEIGHT_NORMAL);
	pCommandFormat = CreateTextFormat(mono, 13.0f, DWRITE_FONT_WEIGHT_NORMAL);
}

ComPtr<IDWriteTextFormat> LauncherView::CreateTextFormat(const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight, bool isWrapped)
{
	HRESULT hr;

	ComPtr<IDWriteTextFormat> pFormat;
	THROW_ERROR_NO_MSGS(pWriteFactory->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &pFormat));
	THROW_ERROR_NO_MSGS(pFormat->SetWordWrapping(isWrapped ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP));

	// what doesn't fit ends with an ellipsis
	ComPtr<IDWriteInlineObject> pEllipsis;
	THROW_ERROR_NO_MSGS(pWriteFactory->CreateEllipsisTrimmingSign(pFormat.Get(), &pEllipsis));

	const DWRITE_TRIMMING trimming = { isWrapped ? DWRITE_TRIMMING_GRANULARITY_WORD : DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
	THROW_ERROR_NO_MSGS(pFormat->SetTrimming(&trimming, pEllipsis.Get()));

	return pFormat;
}

const wchar_t* LauncherView::ChooseFontFamily(const wchar_t* preferred, const wchar_t* fallback) const
{
	HRESULT hr;

	ComPtr<IDWriteFontCollection> pFonts;
	THROW_ERROR_NO_MSGS(pWriteFactory->GetSystemFontCollection(&pFonts));

	UINT32 index = 0;
	BOOL exists = FALSE;
	THROW_ERROR_NO_MSGS(pFonts->FindFamilyName(preferred, &index, &exists));

	return exists ? preferred : fallback;
}

void LauncherView::LoadImages()
{
	const std::span<const LauncherSample> samples = GetLauncherSamples();

	for (size_t i = 0; i < samples.size(); i++)
		if (samples[i].imageResource != 0)
			m_cards[i].pImage = DecodeImage(*pImagingFactory.Get(), samples[i].imageResource);
}

// of the adapter which the engine uses, the first one. The header stays without it if DXGI can't tell
void LauncherView::LoadAdapterName()
{
	ComPtr<IDXGIFactory1> pDxgiFactory;
	ComPtr<IDXGIAdapter1> pAdapter;
	DXGI_ADAPTER_DESC1 description = {};

	if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&pDxgiFactory)))
		&& SUCCEEDED(pDxgiFactory->EnumAdapters1(0, &pAdapter))
		&& SUCCEEDED(pAdapter->GetDesc1(&description)))
		m_adapterName = description.Description;
}

void LauncherView::CreateDeviceResources(HWND window)
{
	HRESULT hr;

	THROW_ERROR_NO_MSGS(pFactory->CreateHwndRenderTarget(
		D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(), m_dpi, m_dpi),
		D2D1::HwndRenderTargetProperties(window, D2D1::SizeU(m_pixelWidth, m_pixelHeight)),
		&pTarget));
	THROW_ERROR_NO_MSGS(pTarget.As(&pContext));
	THROW_ERROR_NO_MSGS(pContext->CreateSolidColorBrush(D2D1::ColorF(textColor), &pBrush));

	// colored fringes of ClearType would show on text which moves
	pContext->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

	for (Card& card : m_cards)
	{
		if (card.pImage == nullptr)
			continue;

		ComPtr<ID2D1Bitmap1> pBitmap;
		THROW_ERROR_NO_MSGS(pContext->CreateBitmapFromWicBitmap(card.pImage.Get(), nullptr, &pBitmap));
		THROW_ERROR_NO_MSGS(pContext->CreateBitmapBrush(pBitmap.Get(),
			D2D1::BitmapBrushProperties1(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC),
			&card.pImageBrush));
	}
}

void LauncherView::DiscardDeviceResources()
{
	for (Card& card : m_cards)
		card.pImageBrush.Reset();

	pBrush.Reset();
	pContext.Reset();
	pTarget.Reset();
}

D2D1_RECT_F LauncherView::GetCardRect(size_t index) const
{
	const float left = SnapToPixel(m_contentLeft + float(index % m_columns) * (m_cardWidth + gap));
	const float top = SnapToPixel(headerHeight + gridTop + float(index / m_columns) * (m_cardHeight + gap));

	return { left, top, SnapToPixel(left + m_cardWidth), SnapToPixel(top + m_cardHeight) };
}

float LauncherView::GetViewportHeight() const
{
	return (std::max)(m_height - headerHeight - footerHeight, 0.0f);
}

float LauncherView::SnapToPixel(float value) const
{
	return std::round(value * m_dpi / 96.0f) * 96.0f / m_dpi;
}

void LauncherView::DrawBackground()
{
	pContext->Clear(D2D1::ColorF(backgroundColor));

	// glow of the fire in the top left corner
	const D2D1_GRADIENT_STOP stops[] =
	{
		{ 0.0f, D2D1::ColorF(accentColor, 0.16f) },
		{ 0.35f, D2D1::ColorF(accentColor, 0.07f) },
		{ 0.7f, D2D1::ColorF(accentColor, 0.015f) },
		{ 1.0f, D2D1::ColorF(accentColor, 0.0f) }
	};

	HRESULT hr;

	ComPtr<ID2D1RadialGradientBrush> pGlow;
	THROW_ERROR_NO_MSGS(pContext->CreateRadialGradientBrush(
		D2D1::RadialGradientBrushProperties(D2D1::Point2F(80.0f, -40.0f), D2D1::Point2F(), 760.0f, 460.0f),
		CreateGradientStops(stops).Get(), &pGlow));

	pContext->FillRectangle(D2D1::RectF(0.0f, 0.0f, m_width, m_height), pGlow.Get());
}

void LauncherView::DrawHeader()
{
	HRESULT hr;

	const float left = m_contentLeft;
	const float right = m_contentLeft + m_contentWidth;

	{
		constexpr std::wstring_view title = L"TELEIOS ENGINE";

		const ComPtr<IDWriteTextLayout> pLayout = CreateTextLayout(title, pTitleFormat.Get(), m_contentWidth, 42.0f);

		ComPtr<IDWriteTextLayout1> pSpacedLayout;
		THROW_ERROR_NO_MSGS(pLayout.As(&pSpacedLayout));
		THROW_ERROR_NO_MSGS(pSpacedLayout->SetCharacterSpacing(0.0f, 4.0f, 0.0f, { 0, UINT32(title.size()) }));

		SetColor(textColor);
		pContext->DrawTextLayout(D2D1::Point2F(left - 1.0f, 18.0f), pLayout.Get(), pBrush.Get());
	}

	// short stroke of the accent color before the subtitle
	FillRounded({ left, 68.0f, left + 18.0f, 71.0f }, 1.5f, accentColor);
	DrawLabel(L"Pick a sample", pSubtitleFormat.Get(), { left + 28.0f, 60.0f, right, 80.0f }, mutedColor);

#ifdef _DEBUG
	constexpr const wchar_t* configuration = L"Debug build";
#else
	constexpr const wchar_t* configuration = L"Release build";
#endif

	// right of the title, which is about 330 wide
	const float infoLeft = (std::max)(left + 340.0f, right - 420.0f);

	DrawLabel(m_adapterName, pSmallFormat.Get(), { infoLeft, 30.0f, right, 48.0f }, mutedColor, DWRITE_TEXT_ALIGNMENT_TRAILING);
	DrawLabel(configuration, pSmallFormat.Get(), { infoLeft, 49.0f, right, 67.0f }, mutedColor, DWRITE_TEXT_ALIGNMENT_TRAILING);
}

void LauncherView::DrawCards(const LauncherViewState& state)
{
	const D2D1_RECT_F viewport = { 0.0f, headerHeight, m_width, m_height - footerHeight };

	if (viewport.bottom <= viewport.top)
		return;

	// cards fade out at an edge behind which there are more
	const float fade = 36.0f / (viewport.bottom - viewport.top);
	const float topAlpha = 1.0f - std::clamp(state.scroll / 24.0f, 0.0f, 1.0f);
	const float bottomAlpha = 1.0f - std::clamp((GetMaxScroll() - state.scroll) / 24.0f, 0.0f, 1.0f);

	const D2D1_GRADIENT_STOP stops[] =
	{
		{ 0.0f, D2D1::ColorF(0, topAlpha) },
		{ fade / 2.0f, D2D1::ColorF(0, 1.0f) },
		{ 1.0f - fade, D2D1::ColorF(0, 1.0f) },
		{ 1.0f, D2D1::ColorF(0, bottomAlpha) }
	};

	HRESULT hr;

	ComPtr<ID2D1LinearGradientBrush> pMask;
	THROW_ERROR_NO_MSGS(pContext->CreateLinearGradientBrush(
		D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.0f, viewport.top), D2D1::Point2F(0.0f, viewport.bottom)),
		CreateGradientStops(stops).Get(), &pMask));

	pContext->PushLayer(D2D1::LayerParameters(viewport, nullptr, D2D1_ANTIALIAS_MODE_ALIASED, D2D1::IdentityMatrix(), 1.0f, pMask.Get()), nullptr);

	const float scroll = SnapToPixel(state.scroll);

	// highlighted cards last, their shadows lie on their neighbours
	for (int isHighlighted = 0; isHighlighted < 2; isHighlighted++)
		for (size_t i = 0; i < m_cards.size(); i++)
			if ((state.hover[i] > 0.0f) == (isHighlighted != 0))
				DrawCard(i, Smooth(state.hover[i]), Smooth(state.press[i]), scroll);

	pContext->PopLayer();
}

void LauncherView::DrawCard(size_t index, float hover, float press, float scroll)
{
	const LauncherSample& sample = GetLauncherSamples()[index];
	const D2D1_RECT_F rect = Offset(GetCardRect(index), 0.0f, -scroll);

	if (rect.bottom < headerHeight - 30.0f || rect.top > m_height - footerHeight + 30.0f)
		return;

	// rises a little when highlighted, shrinks a little when pressed
	const D2D1_POINT_2F center = { (rect.left + rect.right) / 2.0f, (rect.top + rect.bottom) / 2.0f };
	const float scale = 1.0f - 0.025f * press;

	pContext->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, center) * D2D1::Matrix3x2F::Translation(0.0f, -4.0f * hover * (1.0f - press)));

	// soft shadow of layers, each a bit larger than the one before
	if (hover > 0.0f)
		for (int i = 1; i <= 10; i++)
		{
			const float spread = 1.6f * float(i);

			FillRounded(Offset(Inflate(rect, spread - 4.0f), 0.0f, 8.0f), cardRadius + spread, 0x000000, 0.07f * hover);
		}

	FillRounded(rect, cardRadius, Mix(cardColor, cardHoverColor, hover));

	const float imageHeight = m_cardHeight - cardTextHeight;
	const D2D1_RECT_F image = { rect.left, rect.top, rect.right, rect.top + imageHeight };

	DrawImage(index, image, 1.0f + 0.05f * hover);

	// keeps the edge of a dark image apart from the card
	FillRounded({ image.left, image.bottom - 1.0f, image.right, image.bottom }, 0.0f, 0xFFFFFF, 0.07f);

	const float textLeft = rect.left + cardPadding;
	const float textRight = rect.right - cardPadding;

	DrawLabel(sample.title, pCardTitleFormat.Get(), { textLeft, image.bottom + 11.0f, textRight, image.bottom + 33.0f }, textColor);
	DrawLabel(sample.description, pDescriptionFormat.Get(), { textLeft, image.bottom + 39.0f, textRight, image.bottom + 75.0f }, mutedColor);

	// the border turns into the accent color, a dark line inside of it keeps it apart from red and bright images
	if (hover > 0.0f)
	{
		SetColor(0x000000, 0.55f * hover);
		pContext->DrawRoundedRectangle(D2D1::RoundedRect(Inflate(rect, -2.5f), cardRadius - 2.5f, cardRadius - 2.5f), pBrush.Get(), 1.0f);
	}

	SetColor(Mix(borderColor, accentColor, hover));
	pContext->DrawRoundedRectangle(D2D1::RoundedRect(Inflate(rect, -0.5f * (1.0f + hover)), cardRadius - 0.5f, cardRadius - 0.5f), pBrush.Get(), 1.0f + hover);

	pContext->SetTransform(D2D1::Matrix3x2F::Identity());
}

void LauncherView::DrawImage(size_t index, const D2D1_RECT_F& rect, float zoom)
{
	const LauncherSample& sample = GetLauncherSamples()[index];
	const Card& card = m_cards[index];

	const float width = rect.right - rect.left;
	const float height = rect.bottom - rect.top;
	const D2D1_POINT_2F center = { rect.left + width / 2.0f, rect.top + height / 2.0f };

	// reaches below the clip, so that only the upper corners are round
	const D2D1_ROUNDED_RECT shape = D2D1::RoundedRect({ rect.left, rect.top, rect.right, rect.bottom + cardRadius }, cardRadius, cardRadius);

	pContext->PushAxisAlignedClip(rect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

	if (card.pImageBrush != nullptr)
	{
		ComPtr<ID2D1Bitmap> pBitmap;
		card.pImageBrush->GetBitmap(&pBitmap);

		// covers the rect and is cut off at the sides, if the image has another shape
		const D2D1_SIZE_F size = pBitmap->GetSize();
		const float imageScale = (std::max)(width / size.width, height / size.height) * zoom;

		card.pImageBrush->SetTransform(D2D1::Matrix3x2F::Scale(imageScale, imageScale)
			* D2D1::Matrix3x2F::Translation(center.x - size.width * imageScale / 2.0f, center.y - size.height * imageScale / 2.0f));

		pContext->FillRoundedRectangle(shape, card.pImageBrush.Get());
	}
	else
	{
		const bool hasIllustration = sample.imageResource == 0;
		const unsigned int top = hasIllustration ? 0x1B2130 : Mix(cardColor, sample.accentColor, 0.55f);
		const unsigned int bottom = hasIllustration ? 0x10131B : Mix(backgroundColor, sample.accentColor, 0.12f);

		const D2D1_GRADIENT_STOP stops[] = { { 0.0f, D2D1::ColorF(top) }, { 1.0f, D2D1::ColorF(bottom) } };

		HRESULT hr;

		ComPtr<ID2D1LinearGradientBrush> pGradient;
		THROW_ERROR_NO_MSGS(pContext->CreateLinearGradientBrush(
			D2D1::LinearGradientBrushProperties(D2D1::Point2F(rect.left, rect.top), D2D1::Point2F(rect.right, rect.bottom)),
			CreateGradientStops(stops).Get(), &pGradient));

		pContext->FillRoundedRectangle(shape, pGradient.Get());

		if (hasIllustration)
		{
			D2D1_MATRIX_3X2_F previous;
			pContext->GetTransform(&previous);
			pContext->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom, center) * *D2D1::Matrix3x2F::ReinterpretBaseType(&previous));

			DrawNetworkIllustration(rect);

			pContext->SetTransform(previous);
		}
	}

	pContext->PopAxisAlignedClip();
}

// a server with its clients, and the direct links of peer to peer between them
void LauncherView::DrawNetworkIllustration(const D2D1_RECT_F& rect)
{
	const float width = rect.right - rect.left;
	const float height = rect.bottom - rect.top;
	const float unit = height / 160.0f; // drawn for an image of this height

	const auto at = [&](float x, float y)
		{
			return D2D1::Point2F(rect.left + x * width, rect.top + y * height);
		};

	// grid of dots
	SetColor(mutedColor, 0.14f);

	for (float y = 10.0f * unit; y < height; y += 20.0f * unit)
		for (float x = std::fmod(width / 2.0f, 20.0f * unit); x < width; x += 20.0f * unit)
			pContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(rect.left + x, rect.top + y), unit, unit), pBrush.Get());

	const D2D1_POINT_2F server = at(0.5f, 0.5f);
	const D2D1_POINT_2F clients[] = { at(0.17f, 0.27f), at(0.82f, 0.23f), at(0.84f, 0.74f), at(0.19f, 0.76f) };

	// glow of the server
	for (int i = 6; i >= 1; i--)
	{
		const float radius = (20.0f + 6.0f * float(i)) * unit;

		SetColor(accentColor, 0.03f);
		pContext->FillEllipse(D2D1::Ellipse(server, radius, radius), pBrush.Get());
	}

	SetColor(0x6C8CC8, 0.6f);

	for (size_t i = 0; i < std::size(clients); i++)
		pContext->DrawLine(clients[i], clients[(i + 1) % std::size(clients)], pBrush.Get(), 1.2f * unit, pDashedStroke.Get());

	for (size_t i = 0; i < std::size(clients); i++)
	{
		SetColor(accentColor, 0.65f);
		pContext->DrawLine(server, clients[i], pBrush.Get(), 1.6f * unit);

		// a packet on its way
		const float way = 0.42f + 0.11f * float(i);
		const D2D1_POINT_2F packet = { server.x + (clients[i].x - server.x) * way, server.y + (clients[i].y - server.y) * way };

		SetColor(0xFFD2B0);
		pContext->FillEllipse(D2D1::Ellipse(packet, 2.8f * unit, 2.8f * unit), pBrush.Get());
	}

	// the clients, screens on a stand
	for (const D2D1_POINT_2F& client : clients)
	{
		SetColor(0x1D2330);
		pContext->FillEllipse(D2D1::Ellipse(client, 17.0f * unit, 17.0f * unit), pBrush.Get());
		SetColor(0x6C8CC8);
		pContext->DrawEllipse(D2D1::Ellipse(client, 17.0f * unit, 17.0f * unit), pBrush.Get(), 1.5f * unit);

		SetColor(textColor, 0.9f);
		pContext->DrawRoundedRectangle(D2D1::RoundedRect({ client.x - 8.0f * unit, client.y - 7.0f * unit, client.x + 8.0f * unit, client.y + 4.0f * unit },
			2.0f * unit, 2.0f * unit), pBrush.Get(), 1.5f * unit);
		pContext->DrawLine({ client.x - 4.0f * unit, client.y + 8.0f * unit }, { client.x + 4.0f * unit, client.y + 8.0f * unit }, pBrush.Get(), 1.5f * unit);
	}

	// the server, a rack of three
	SetColor(0x241A17);
	pContext->FillEllipse(D2D1::Ellipse(server, 26.0f * unit, 26.0f * unit), pBrush.Get());
	SetColor(accentColor);
	pContext->DrawEllipse(D2D1::Ellipse(server, 26.0f * unit, 26.0f * unit), pBrush.Get(), 2.0f * unit);

	for (int i = -1; i <= 1; i++)
	{
		const float y = server.y + 9.0f * unit * float(i);

		SetColor(textColor, 0.95f);
		pContext->DrawRoundedRectangle(D2D1::RoundedRect({ server.x - 12.0f * unit, y - 3.0f * unit, server.x + 12.0f * unit, y + 3.0f * unit },
			1.5f * unit, 1.5f * unit), pBrush.Get(), 1.3f * unit);

		SetColor(accentColor);
		pContext->FillEllipse(D2D1::Ellipse({ server.x + 7.0f * unit, y }, 1.4f * unit, 1.4f * unit), pBrush.Get());
	}
}

void LauncherView::DrawScrollbar(float scroll)
{
	const float maxScroll = GetMaxScroll();
	const float track = GetViewportHeight() - 16.0f;

	if (maxScroll <= 0.0f || track <= 0.0f)
		return;

	const float thumb = (std::max)(track * GetViewportHeight() / (GetViewportHeight() + maxScroll), 32.0f);
	const float top = headerHeight + 8.0f + (track - thumb) * scroll / maxScroll;

	FillRounded({ m_width - 10.0f, top, m_width - 6.0f, top + thumb }, 2.0f, mutedColor, 0.35f);
}

void LauncherView::DrawFooter(const LauncherViewState& state)
{
	const float left = m_contentLeft;
	const float right = m_contentLeft + m_contentWidth;
	const float top = SnapToPixel(m_height - footerHeight);
	const float textTop = top + 17.0f;

	FillRounded({ 0.0f, top, m_width, m_height }, 0.0f, backgroundColor);
	FillRounded({ 0.0f, top, m_width, top + SnapToPixel(1.0f) }, 0.0f, borderColor);

	// keys on the right
	constexpr std::wstring_view keys = L"Enter  start      Esc  quit";
	constexpr float keysWidth = 170.0f;

	{
		const ComPtr<IDWriteTextLayout> pLayout = CreateTextLayout(keys, pSmallFormat.Get(), keysWidth, 18.0f);

		HRESULT hr;

		ComPtr<ID2D1SolidColorBrush> pKeyBrush;
		THROW_ERROR_NO_MSGS(pContext->CreateSolidColorBrush(D2D1::ColorF(textColor), &pKeyBrush));
		THROW_ERROR_NO_MSGS(pLayout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING));
		THROW_ERROR_NO_MSGS(pLayout->SetDrawingEffect(pKeyBrush.Get(), { 0, 5 }));
		THROW_ERROR_NO_MSGS(pLayout->SetDrawingEffect(pKeyBrush.Get(), { UINT32(keys.find(L"Esc")), 3 }));

		SetColor(mutedColor);
		pContext->DrawTextLayout(D2D1::Point2F(right - keysWidth, textTop + 1.0f), pLayout.Get(), pBrush.Get());
	}

	const float textRight = right - keysWidth - 24.0f;

	if (!state.status.empty())
	{
		DrawLabel(state.status, pSubtitleFormat.Get(), { left, textTop - 1.0f, textRight, textTop + 21.0f }, errorColor);
		return;
	}

	if (state.argument == nullptr)
	{
		DrawLabel(L"Every sample also starts directly from the command line", pSmallFormat.Get(), { left, textTop + 1.0f, textRight, textTop + 19.0f }, mutedColor);
		return;
	}

	// the command of the highlighted card, its argument in the accent color
	const std::wstring command = std::format(L"Sandbox.exe {}", state.argument);
	const ComPtr<IDWriteTextLayout> pLayout = CreateTextLayout(command, pCommandFormat.Get(), (std::max)(textRight - left - 20.0f, 0.0f), 20.0f);

	HRESULT hr;

	DWRITE_TEXT_METRICS metrics = {};
	THROW_ERROR_NO_MSGS(pLayout->GetMetrics(&metrics));

	ComPtr<ID2D1SolidColorBrush> pArgumentBrush;
	THROW_ERROR_NO_MSGS(pContext->CreateSolidColorBrush(D2D1::ColorF(accentColor), &pArgumentBrush));

	const UINT32 argumentStart = UINT32(command.find(L' ') + 1);
	THROW_ERROR_NO_MSGS(pLayout->SetDrawingEffect(pArgumentBrush.Get(), { argumentStart, UINT32(command.size()) - argumentStart }));

	FillRounded({ left, textTop - 5.0f, left + metrics.width + 20.0f, textTop + 23.0f }, 6.0f, cardColor);

	SetColor(textColor);
	pContext->DrawTextLayout(D2D1::Point2F(left + 10.0f, SnapToPixel(textTop + 9.0f - metrics.height / 2.0f)), pLayout.Get(), pBrush.Get());
}

void LauncherView::SetColor(unsigned int color, float alpha)
{
	pBrush->SetColor(D2D1::ColorF(color, alpha));
}

void LauncherView::FillRounded(const D2D1_RECT_F& rect, float radius, unsigned int color, float alpha)
{
	SetColor(color, alpha);
	pContext->FillRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), pBrush.Get());
}

void LauncherView::DrawLabel(std::wstring_view text, IDWriteTextFormat* format, const D2D1_RECT_F& rect, unsigned int color, DWRITE_TEXT_ALIGNMENT alignment)
{
	if (text.empty() || rect.right <= rect.left)
		return;

	const ComPtr<IDWriteTextLayout> pLayout = CreateTextLayout(text, format, rect.right - rect.left, rect.bottom - rect.top);

	HRESULT hr;

	THROW_ERROR_NO_MSGS(pLayout->SetTextAlignment(alignment));

	SetColor(color);
	pContext->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), pLayout.Get(), pBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

ComPtr<IDWriteTextLayout> LauncherView::CreateTextLayout(std::wstring_view text, IDWriteTextFormat* format, float width, float height)
{
	HRESULT hr;

	ComPtr<IDWriteTextLayout> pLayout;
	THROW_ERROR_NO_MSGS(pWriteFactory->CreateTextLayout(text.data(), UINT32(text.size()), format, width, height, &pLayout));

	return pLayout;
}

ComPtr<ID2D1GradientStopCollection> LauncherView::CreateGradientStops(std::span<const D2D1_GRADIENT_STOP> stops)
{
	HRESULT hr;

	ComPtr<ID2D1GradientStopCollection> pStops;
	THROW_ERROR_NO_MSGS(pContext->CreateGradientStopCollection(stops.data(), UINT32(stops.size()), &pStops));

	return pStops;
}
