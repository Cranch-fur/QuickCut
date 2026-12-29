#include "LoadingOverlay.h"

#include "Core/Rendering.h"
#include "Core/Theme.h"

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <future>
#include <thread>





namespace
{
	using namespace Gdiplus;

	constexpr UINT_PTR frameTimerId = 1;
	constexpr UINT frameInterval = 16; // About 60 pictures a second, as long as the sign is there.
	const wchar_t* const overlayClassName = L"QuickCutLoadingOverlay";

	/* Colors of the sign, taken from the palette of the program: the plate is a flyout, the arc has the accent color. */
	struct SignColors
	{
		LightWinUI3::Color plate;
		LightWinUI3::Color border;
		LightWinUI3::Color text;
		LightWinUI3::Color accent;
		LightWinUI3::Color track;
	};

	/* How the sign looks: a rounded plate like the flyouts of the program, a turning arc in its accent color and a line of text. */
	struct Sign
	{
		HWND window = nullptr;
		HWND owner = nullptr;
		std::wstring text;
		SignColors colors;
		float scale = 1.0f;
		int width = 0;
		int height = 0;
		float spinnerSize = 0.0f;
		float textLeft = 0.0f;
		float textWidth = 0.0f;

		HDC memoryDc = nullptr;
		HBITMAP bitmap = nullptr;
		HGDIOBJ oldBitmap = nullptr;
		BYTE* pixels = nullptr;
		Font* font = nullptr;

		std::chrono::steady_clock::time_point startTime;
		bool isShown = false;
	};

	Gdiplus::Color ToGdiplusColor(const LightWinUI3::Color& color)
	{
		return Gdiplus::Color(color.A(), color.R(), color.G(), color.B());
	}

	/* The DPI scale of the monitor the window is on, 1.0 = 96 DPI. */
	float GetWindowScale(HWND window)
	{
		typedef UINT(WINAPI* GetDpiForWindowFunction)(HWND);
		static GetDpiForWindowFunction getDpiForWindow = (GetDpiForWindowFunction)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
		UINT dpi = 0;
		if (getDpiForWindow != nullptr)
			dpi = getDpiForWindow(window);
		else
		{
			HDC screen = GetDC(nullptr);
			dpi = screen != nullptr ? (UINT)GetDeviceCaps(screen, LOGPIXELSX) : 96;
			if (screen != nullptr)
				ReleaseDC(nullptr, screen);
		}
		return dpi > 0 ? dpi / 96.0f : 1.0f;
	}

	void MakeRoundedRect(GraphicsPath& path, const RectF& rect, float radius)
	{
		float diameter = radius * 2.0f;
		path.AddArc(rect.X, rect.Y, diameter, diameter, 180.0f, 90.0f);
		path.AddArc(rect.X + rect.Width - diameter, rect.Y, diameter, diameter, 270.0f, 90.0f);
		path.AddArc(rect.X + rect.Width - diameter, rect.Y + rect.Height - diameter, diameter, diameter, 0.0f, 90.0f);
		path.AddArc(rect.X, rect.Y + rect.Height - diameter, diameter, diameter, 90.0f, 90.0f);
		path.CloseFigure();
	}

	/* Draws one picture of the sign. The window is layered, so the pixels are handed to Windows with their alpha. */
	void PaintSign(Sign* sign)
	{
		if (sign == nullptr || sign->window == nullptr || sign->pixels == nullptr)
			return;

		/* Only over the window while it's in front: a message box or another program takes its place. */
		HWND foreground = GetForegroundWindow();
		bool isActive = IsWindow(sign->owner) && IsWindowVisible(sign->owner) && IsIconic(sign->owner) == FALSE &&
			(foreground == sign->owner || (foreground != nullptr && IsChild(sign->owner, foreground)));
		if (isActive == false)
		{
			if (sign->isShown)
			{
				ShowWindow(sign->window, SW_HIDE);
				sign->isShown = false;
			}
			return;
		}

		double elapsedMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - sign->startTime).count();
		float fade = (float)std::min(1.0, elapsedMs / 150.0); // Comes in softly, so a quick load doesn't flash.
		float angle = (float)(std::fmod(elapsedMs, 1100.0) / 1100.0 * 360.0);

		std::memset(sign->pixels, 0, (size_t)sign->width * sign->height * 4);
		{
			Bitmap canvas(sign->width, sign->height, sign->width * 4, PixelFormat32bppPARGB, sign->pixels);
			Graphics graphics(&canvas);
			graphics.SetSmoothingMode(SmoothingModeAntiAlias);
			graphics.SetPixelOffsetMode(PixelOffsetModeHighQuality);
			graphics.SetTextRenderingHint(TextRenderingHintAntiAlias);

			float inset = 0.5f * sign->scale;
			RectF plate(inset, inset, sign->width - inset * 2.0f, sign->height - inset * 2.0f);
			float radius = plate.Height * 0.5f;
			GraphicsPath shape(FillModeWinding);
			MakeRoundedRect(shape, plate, radius);

			/* A soft shadow below the plate, the plate itself and a fine border. */
			GraphicsPath shadow(FillModeWinding);
			MakeRoundedRect(shadow, RectF(plate.X, plate.Y + 2.0f * sign->scale, plate.Width, plate.Height), radius);
			SolidBrush shadowBrush(Gdiplus::Color(48, 0, 0, 0));
			graphics.FillPath(&shadowBrush, &shadow);
			SolidBrush plateBrush(ToGdiplusColor(sign->colors.plate));
			graphics.FillPath(&plateBrush, &shape);
			Pen borderPen(ToGdiplusColor(sign->colors.border), 1.0f * sign->scale);
			graphics.DrawPath(&borderPen, &shape);

			/* The turning arc in the accent color of the program, with a short fading tail. */
			float centerX = 18.0f * sign->scale + sign->spinnerSize * 0.5f;
			float centerY = sign->height * 0.5f;
			float spinnerRadius = sign->spinnerSize * 0.5f;
			RectF circle(centerX - spinnerRadius, centerY - spinnerRadius, spinnerRadius * 2.0f, spinnerRadius * 2.0f);
			Pen trackPen(ToGdiplusColor(sign->colors.track), 2.0f * sign->scale);
			graphics.DrawEllipse(&trackPen, circle);
			Gdiplus::Color accent = ToGdiplusColor(sign->colors.accent);
			Pen trailPen(Gdiplus::Color(90, accent.GetR(), accent.GetG(), accent.GetB()), 2.4f * sign->scale);
			trailPen.SetStartCap(LineCapRound);
			trailPen.SetEndCap(LineCapRound);
			graphics.DrawArc(&trailPen, circle, angle - 60.0f, 40.0f);
			Pen arcPen(accent, 2.4f * sign->scale);
			arcPen.SetStartCap(LineCapRound);
			arcPen.SetEndCap(LineCapRound);
			graphics.DrawArc(&arcPen, circle, angle, 115.0f);

			/* The text, centered beside the arc. */
			if (sign->font != nullptr)
			{
				SolidBrush textBrush(ToGdiplusColor(sign->colors.text));
				StringFormat format;
				format.SetAlignment(StringAlignmentNear);
				format.SetLineAlignment(StringAlignmentCenter);
				format.SetFormatFlags(StringFormatFlagsNoWrap);
				format.SetTrimming(StringTrimmingEllipsisCharacter);
				RectF textArea(sign->textLeft, 0.0f, sign->textWidth, (float)sign->height);
				graphics.DrawString(sign->text.c_str(), (INT)sign->text.size(), sign->font, textArea, &format, &textBrush);
			}
		}

		RECT ownerRect = {};
		if (GetWindowRect(sign->owner, &ownerRect) == FALSE)
			return;

		int margin = (int)std::lround(44.0f * sign->scale);
		int x = ownerRect.left + ((ownerRect.right - ownerRect.left) - sign->width) / 2;
		int y = std::max(ownerRect.top + (int)std::lround(48.0f * sign->scale), ownerRect.bottom - margin - sign->height);

		POINT destination = { x, y };
		SIZE size = { sign->width, sign->height };
		POINT source = { 0, 0 };
		BLENDFUNCTION blend = {};
		blend.BlendOp = AC_SRC_OVER;
		blend.SourceConstantAlpha = (BYTE)std::lround(255.0f * fade);
		blend.AlphaFormat = AC_SRC_ALPHA;
		UpdateLayeredWindow(sign->window, nullptr, &destination, &size, sign->memoryDc, &source, 0, &blend, ULW_ALPHA);

		if (sign->isShown == false)
		{
			ShowWindow(sign->window, SW_SHOWNOACTIVATE);
			sign->isShown = true;
		}
	}

	LRESULT CALLBACK SignWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
	{
		Sign* sign = (Sign*)GetWindowLongPtrW(window, GWLP_USERDATA);
		switch (message)
		{
			case WM_NCCREATE:
			{
				CREATESTRUCTW* create = (CREATESTRUCTW*)lParam;
				SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)create->lpCreateParams);
				break;
			}
			case WM_TIMER:
				if (wParam == frameTimerId && sign != nullptr)
					PaintSign(sign);
				return 0;

			case WM_MOUSEACTIVATE:
				return MA_NOACTIVATE;

			case WM_ERASEBKGND:
				return 1;

			case WM_CLOSE:
				DestroyWindow(window);
				return 0;

			case WM_DESTROY:
				KillTimer(window, frameTimerId);
				PostQuitMessage(0);
				return 0;
		}
		return DefWindowProcW(window, message, wParam, lParam);
	}

	ATOM RegisterSignClass()
	{
		static std::once_flag once;
		static ATOM atom = 0;
		std::call_once(once, []()
		{
			WNDCLASSEXW type = {};
			type.cbSize = sizeof(WNDCLASSEXW);
			type.style = CS_HREDRAW | CS_VREDRAW;
			type.lpfnWndProc = SignWindowProc;
			type.hInstance = GetModuleHandleW(nullptr);
			type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
			type.lpszClassName = overlayClassName;
			atom = RegisterClassExW(&type);
		});
		return atom;
	}

	/* Measures the text and makes the memory picture the sign is drawn on. */
	bool CreateSignSurface(Sign* sign)
	{
		sign->scale = GetWindowScale(sign->owner);
		sign->height = (int)std::lround(52.0f * sign->scale);
		sign->spinnerSize = 22.0f * sign->scale;
		float fontHeight = 14.0f * sign->scale;
		sign->font = new Font(L"Segoe UI", fontHeight, FontStyleRegular, UnitPixel);
		if (sign->font->GetLastStatus() != Ok)
		{
			delete sign->font;
			sign->font = nullptr;
		}

		float textWidth = (float)sign->text.size() * fontHeight * 0.55f;
		if (sign->font != nullptr)
		{
			Bitmap measureBitmap(1, 1, PixelFormat32bppPARGB);
			Graphics measure(&measureBitmap);
			RectF bounds;
			measure.MeasureString(sign->text.c_str(), (INT)sign->text.size(), sign->font, PointF(0.0f, 0.0f), &bounds);
			textWidth = bounds.Width;
		}

		float padding = 18.0f * sign->scale;
		float gap = 12.0f * sign->scale;
		sign->textLeft = padding + sign->spinnerSize + gap;
		sign->textWidth = std::ceil(textWidth) + 2.0f;
		sign->width = std::max((int)std::lround(sign->textLeft + sign->textWidth + padding), (int)std::lround(180.0f * sign->scale));

		BITMAPINFO info = {};
		info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		info.bmiHeader.biWidth = sign->width;
		info.bmiHeader.biHeight = -sign->height; // Top down, like the pixels of the rest of the program.
		info.bmiHeader.biPlanes = 1;
		info.bmiHeader.biBitCount = 32;
		info.bmiHeader.biCompression = BI_RGB;
		HDC screen = GetDC(nullptr);
		sign->memoryDc = CreateCompatibleDC(screen);
		void* bits = nullptr;
		sign->bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
		if (screen != nullptr)
			ReleaseDC(nullptr, screen);
		if (sign->memoryDc == nullptr || sign->bitmap == nullptr || bits == nullptr)
			return false;

		sign->pixels = (BYTE*)bits;
		sign->oldBitmap = SelectObject(sign->memoryDc, sign->bitmap);
		return true;
	}

	void DestroySignSurface(Sign* sign)
	{
		if (sign->memoryDc != nullptr && sign->oldBitmap != nullptr)
			SelectObject(sign->memoryDc, sign->oldBitmap);
		if (sign->bitmap != nullptr)
			DeleteObject(sign->bitmap);
		if (sign->memoryDc != nullptr)
			DeleteDC(sign->memoryDc);
		delete sign->font;
		sign->font = nullptr;
	}
}




struct QuickCut::LoadingOverlay::Impl
{
	HWND owner = nullptr;
	std::wstring text;
	SignColors colors;
	std::atomic<HWND> window{ nullptr };
	std::atomic<bool> isStopping{ false };
	std::promise<void> ready;
	std::future<void> readyFuture;
	std::thread thread;

	void Run();
};

/* The thread of the sign: its window, its timer and its own small message loop, so the window of the program can be busy. */
void QuickCut::LoadingOverlay::Impl::Run()
{
	Sign sign;
	sign.owner = owner;
	sign.text = text;
	sign.colors = colors;
	sign.startTime = std::chrono::steady_clock::now();

	HWND handle = nullptr;
	if (RegisterSignClass() != 0 && CreateSignSurface(&sign))
	{
		handle = CreateWindowExW
		(
			WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
			overlayClassName, L"", WS_POPUP, 0, 0, sign.width, sign.height,
			nullptr, nullptr, GetModuleHandleW(nullptr), &sign
		);
	}
	if (handle != nullptr)
	{
		sign.window = handle;
		window.store(handle);
		SetTimer(handle, frameTimerId, frameInterval, nullptr);
		PaintSign(&sign);
		if (isStopping.load())
			PostMessageW(handle, WM_CLOSE, 0, 0);
	}
	ready.set_value();

	if (handle != nullptr)
	{
		MSG message = {};
		while (GetMessageW(&message, nullptr, 0, 0) > 0)
		{
			TranslateMessage(&message);
			DispatchMessageW(&message);
		}
	}
	DestroySignSurface(&sign);
}

QuickCut::LoadingOverlay::LoadingOverlay(void* ownerWindow, const std::wstring& text)
{
	HWND owner = (HWND)ownerWindow;
	if (owner == nullptr || IsWindow(owner) == FALSE || IsWindowVisible(owner) == FALSE)
		return;

	impl = new Impl();
	impl->owner = owner;
	impl->text = text;

	/* The colors of the program right now, read here while the window still paints: the flyout surface, its text and the accent. */
	const LightWinUI3::Palette& palette = LightWinUI3::Theme::GetPalette();
	LightWinUI3::Color plate = palette.flyoutBackground;
	impl->colors.plate = LightWinUI3::Color::FromArgb(244, plate.R(), plate.G(), plate.B());
	impl->colors.border = LightWinUI3::Rendering::Compose(palette.controlStrokeSecondary, plate);
	impl->colors.text = LightWinUI3::Rendering::Compose(palette.textPrimary, plate);
	impl->colors.accent = palette.accentDefault;
	impl->colors.track = LightWinUI3::Rendering::Compose(palette.controlStrokeSecondary, plate);

	impl->readyFuture = impl->ready.get_future();
	impl->thread = std::thread([this]() { impl->Run(); });
	impl->readyFuture.wait_for(std::chrono::milliseconds(500)); // Never holds up the work for long; the sign comes up in a few milliseconds.
}

QuickCut::LoadingOverlay::~LoadingOverlay()
{
	Stop();
}

void QuickCut::LoadingOverlay::Stop()
{
	if (impl == nullptr)
		return;

	impl->isStopping.store(true);
	HWND handle = impl->window.load();
	if (handle != nullptr && IsWindow(handle))
		PostMessageW(handle, WM_CLOSE, 0, 0);
	if (impl->thread.joinable())
		impl->thread.join();
	delete impl;
	impl = nullptr;
}
