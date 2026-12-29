#include "EditorMeters.h"

#include <algorithm>
#include <cmath>

#include "Core/Rendering.h"
#include "Core/Typography.h"
#include "Language.h"






QuickCut::EditorLevelMeter::EditorLevelMeter()
{
	showsHover = false;
	isMirroredByFlow = false;
	focusable = false;
	toolTipText = Tr(L"Loudness of the left and the right side");
}

void QuickCut::EditorLevelMeter::SetPeaks(float left, float right)
{
	/* The bars jump up at once and fall slowly, otherwise nobody could read them. */
	ULONGLONG now = GetTickCount64();
	double clock = Animator::PreciseClock();
	float fall = 0.0019f * (float)std::min(100.0, clock - lastTime);
	lastTime = clock;
	const float peaks[2] = { left, right };
	bool isChanged = false;
	for (int i = 0; i < 2; i++)
	{
		float level = std::max(0.0f, std::min(1.0f, (20.0f * std::log10(std::max(0.00001f, peaks[i])) + 48.0f) / 48.0f));
		float next = std::max(level, shown[i] - fall);
		isChanged = isChanged || std::fabs(next - shown[i]) > 0.001f;
		shown[i] = std::max(0.0f, next);
		if (level >= highest[i] || now - highestTime[i] > 1200)
		{
			isChanged = isChanged || std::fabs(highest[i] - level) > 0.001f;
			highest[i] = level;
			highestTime[i] = now;
		}
		if (peaks[i] > 1.0f)
			tooLoudTime = now;
	}
	if (isChanged)
		Invalidate();
}

void QuickCut::EditorLevelMeter::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	Color surface = GetParentSurfaceColor();
	float barHeight = std::floor((bounds.height - 3.0f) / 2.0f);
	float width = bounds.width - 5.0f;
	bool isTooLoud = tooLoudTime != 0 && GetTickCount64() - tooLoudTime < 2000;
	for (int i = 0; i < 2; i++)
	{
		float y = i * (barHeight + 3.0f);
		graphics.FillRoundedRectangle(Rendering::Compose(palette.controlFillSecondary, surface), Rect(0.0f, y, width, barHeight), 1.5f);

		/* Green up to -12 dB, yellow up to -3 dB, then red. */
		static const float ends[3] = { 0.75f, 0.9375f, 1.0f };
		static const Color colors[3] = { Color::FromArgb(255, 74, 194, 118), Color::FromArgb(255, 240, 196, 60), Color::FromArgb(255, 236, 84, 76) };
		float from = 0.0f;
		for (int part = 0; part < 3 && shown[i] > from; part++)
		{
			float to = std::min(shown[i], ends[part]);
			graphics.FillRectangle(colors[part], Rect(from * width, y, (to - from) * width, barHeight));
			from = ends[part];
		}
		if (highest[i] > 0.01f)
			graphics.FillRectangle(palette.textPrimary, Rect(std::min(width - 1.0f, highest[i] * width), y, 1.0f, barHeight));
	}
	graphics.FillRectangle(isTooLoud ? Color::FromArgb(255, 236, 84, 76) : Rendering::Compose(palette.controlFillSecondary, surface), Rect(width + 2.0f, 0.0f, 3.0f, barHeight * 2.0f + 3.0f));
}




const wchar_t* QuickCut::GetScopeName(ScopeKind kind)
{
	static const wchar_t* const names[(int)ScopeKind::Count] = { L"Off", L"Brightness", L"RGB parade", L"Vectorscope", L"Histogram" };
	return names[(int)kind];
}

QuickCut::EditorScopes::EditorScopes()
{
	showsHover = false;
	isMirroredByFlow = false; // Dark is on the left in every language.
	focusable = false;
	visible = false;
	cursor = CursorType::Hand;
}

QuickCut::ScopeKind QuickCut::EditorScopes::GetKind() const
{
	return kind;
}

void QuickCut::EditorScopes::SetKind(ScopeKind newKind)
{
	kind = newKind;
	visible = kind != ScopeKind::Off;
	lastTime = 0;
	plot.clear();
	Invalidate();
}

/* A few thousand points are enough to see where everything is. While the video plays it's done ten times a second. */
void QuickCut::EditorScopes::SetPicture(const std::vector<BYTE>& pixels, int width, int height, bool isMoving)
{
	ULONGLONG now = GetTickCount64();
	if (kind == ScopeKind::Off || width < 2 || height < 2 || pixels.size() < (size_t)width * height * 4 || (isMoving && now - lastTime < 100))
		return;

	lastTime = now;
	std::vector<int> counts((size_t)plotWidth * plotHeight * 3, 0);
	int stepX = std::max(1, width / 384);
	int stepY = std::max(1, height / 160);
	auto add = [&counts](int x, int y, int channel)
	{
		if (x >= 0 && x < plotWidth && y >= 0 && y < plotHeight)
			counts[((size_t)y * plotWidth + x) * 3 + channel]++;
	};
	std::vector<int> bars(256 * 3, 0);
	for (int y = 0; y < height; y += stepY)
	{
		const BYTE* row = pixels.data() + (size_t)y * width * 4;
		for (int x = 0; x < width; x += stepX)
		{
			int blue = row[x * 4];
			int green = row[x * 4 + 1];
			int red = row[x * 4 + 2];
			float light = 0.2126f * red + 0.7152f * green + 0.0722f * blue;
			int column = x * plotWidth / width;
			if (kind == ScopeKind::Brightness)
			{
				int place = plotHeight - 1 - (int)(light / 256.0f * plotHeight);
				for (int channel = 0; channel < 3; channel++)
					add(column, place, channel);
			}
			else if (kind == ScopeKind::Parade)
			{
				const int values[3] = { red, green, blue };
				for (int part = 0; part < 3; part++)
					add(part * plotWidth / 3 + column / 3, plotHeight - 1 - values[part] * plotHeight / 256, 2 - part);
			}
			else if (kind == ScopeKind::Vectors)
			{
				float cb = (blue - light) / 1.8556f;
				float cr = (red - light) / 1.5748f;
				int placeX = plotWidth / 2 + (int)(cb / 128.0f * plotHeight / 2);
				int placeY = plotHeight / 2 - (int)(cr / 128.0f * plotHeight / 2);
				for (int channel = 0; channel < 3; channel++)
					add(placeX, placeY, channel);
			}
			else
			{
				bars[(size_t)red]++;
				bars[256 + (size_t)green]++;
				bars[512 + (size_t)blue]++;
			}
		}
	}

	plot.assign((size_t)plotWidth * plotHeight * 4, 0);
	if (kind == ScopeKind::Histogram)
	{
		int most = 1;
		for (size_t i = 0; i < bars.size(); i++)
			most = i % 256 > 0 && i % 256 < 255 ? std::max(most, bars[i]) : most; // Black bars would hide everything else.
		for (int channel = 0; channel < 3; channel++)
		{
			for (int x = 0; x < 256; x++)
			{
				int top = std::min(plotHeight, (int)(std::sqrt((double)bars[(size_t)channel * 256 + x] / most) * plotHeight));
				for (int y = plotHeight - top; y < plotHeight; y++)
					plot[((size_t)y * plotWidth + x) * 4 + 2 - channel] = 200;
			}
		}
	}
	else
	{
		int total = (width / stepX) * (height / stepY);
		float gain = 255.0f * 90.0f / std::max(1, total) * 8.0f;
		for (size_t i = 0; i < (size_t)plotWidth * plotHeight; i++)
		{
			for (int channel = 0; channel < 3; channel++)
				plot[i * 4 + channel] = (BYTE)std::min(255.0f, counts[i * 3 + channel] > 0 ? 50.0f + counts[i * 3 + channel] * gain : 0.0f);
		}
	}
	for (size_t i = 3; i < plot.size(); i += 4)
		plot[i] = 255;
	Invalidate();
}

void QuickCut::EditorScopes::OnPaint(Graphics& graphics)
{
	Rect area = GetLocalBounds();
	Color line = Color::FromArgb(70, 255, 255, 255);
	Color text = Color::FromArgb(255, 215, 218, 224);
	Color back = Color::FromArgb(255, 14, 15, 18);
	graphics.FillRoundedRectangle(back, area, 6.0f);
	Rect inner(8.0f, 20.0f, area.width - 16.0f, area.height - 28.0f);
	if (plot.empty() == false)
	{
		Gdiplus::Bitmap bitmap(plotWidth, plotHeight, plotWidth * 4, PixelFormat32bppRGB, plot.data());
		graphics.DrawImage(&bitmap, inner);
	}
	if (kind == ScopeKind::Vectors)
	{
		Point center(inner.x + inner.width * 0.5f, inner.y + inner.height * 0.5f);
		graphics.DrawCircle(line, center, inner.height * 0.375f, 1.0f);
		graphics.DrawLine(line, Point(center.x - inner.height * 0.5f, center.y), Point(center.x + inner.height * 0.5f, center.y), 1.0f, false);
		graphics.DrawLine(line, Point(center.x, inner.y), Point(center.x, inner.Bottom()), 1.0f, false);
	}
	else if (kind != ScopeKind::Histogram)
	{
		for (int i = 0; i <= 4; i++)
			graphics.FillRectangle(line, Rect(inner.x, std::round(inner.y + inner.height * i / 4.0f), inner.width, 1.0f));
	}
	graphics.DrawText(Tr(GetScopeName(kind)), Typography::GetFont(TextStyle::Caption), Rect(8.0f, 2.0f, area.width - 16.0f, 17.0f), text, back);
	graphics.DrawRoundedRectangle(Color::FromArgb(255, 60, 63, 70), area.Inflate(-0.5f, -0.5f), 6.0f, 1.0f);
}

bool QuickCut::EditorScopes::OnMouseDown(const MouseEventArgs& e)
{
	return e.button == 1;
}

void QuickCut::EditorScopes::OnMouseUp(const MouseEventArgs&)
{
	int next = (int)kind + 1;
	SetKind(next >= (int)ScopeKind::Count ? ScopeKind::Brightness : (ScopeKind)next);
	if (onKindChanged)
		onKindChanged(kind);
}




QuickCut::EditorPreviewMinimap::EditorPreviewMinimap()
{
	showsHover = false;
	isMirroredByFlow = false;
	focusable = false;
	visible = false;
	cursor = CursorType::SizeAll;
}

LightWinUI3::Rect QuickCut::EditorPreviewMinimap::GetImageBounds() const
{
	const float padding = 6.0f;
	float width = std::max(1.0f, bounds.width - padding * 2.0f);
	float height = std::max(1.0f, bounds.height - padding * 2.0f);
	float aspect = std::max(0.05f, imageAspect);
	float shownWidth = width;
	float shownHeight = width / aspect;
	if (shownHeight > height)
	{
		shownHeight = height;
		shownWidth = height * aspect;
	}
	return Rect(padding + (width - shownWidth) * 0.5f, padding + (height - shownHeight) * 0.5f, shownWidth, shownHeight);
}

void QuickCut::EditorPreviewMinimap::SetImageAspect(float aspect)
{
	aspect = std::max(0.05f, std::min(20.0f, aspect));
	if (std::fabs(aspect - imageAspect) < 0.0005f)
		return;
	imageAspect = aspect;
	Invalidate();
}

void QuickCut::EditorPreviewMinimap::SetViewport(const Rect& normalized)
{
	Rect next(std::max(0.0f, std::min(1.0f, normalized.x)), std::max(0.0f, std::min(1.0f, normalized.y)), std::max(0.0f, normalized.width), std::max(0.0f, normalized.height));
	next.width = std::min(next.width, 1.0f - next.x);
	next.height = std::min(next.height, 1.0f - next.y);
	if (std::fabs(next.x - viewport.x) < 0.0005f && std::fabs(next.y - viewport.y) < 0.0005f && std::fabs(next.width - viewport.width) < 0.0005f && std::fabs(next.height - viewport.height) < 0.0005f)
		return;
	viewport = next;
	Invalidate();
}

/* A small copy of the picture that's on the screen, enough to see where a zoomed part lies. */
void QuickCut::EditorPreviewMinimap::SetPicture(int width, int height, const std::vector<BYTE>& pixels)
{
	if (width <= 0 || height <= 0 || pixels.size() < (size_t)width * height * 4)
		return;

	const int largest = 160;
	int newWidth = 0;
	int newHeight = 0;
	if (width >= height)
	{
		newWidth = std::min(width, largest);
		newHeight = std::max(1, (int)std::lround((double)newWidth * height / width));
	}
	else
	{
		newHeight = std::min(height, largest);
		newWidth = std::max(1, (int)std::lround((double)newHeight * width / height));
	}
	thumbnail.resize((size_t)newWidth * newHeight * 4);
	thumbnailWidth = newWidth;
	thumbnailHeight = newHeight;
	for (int y = 0; y < newHeight; y++)
	{
		int sourceY = std::min(height - 1, (int)((long long)y * height / newHeight));
		for (int x = 0; x < newWidth; x++)
		{
			int sourceX = std::min(width - 1, (int)((long long)x * width / newWidth));
			const BYTE* from = &pixels[((size_t)sourceY * width + sourceX) * 4];
			BYTE* to = &thumbnail[((size_t)y * newWidth + x) * 4];
			to[0] = from[0];
			to[1] = from[1];
			to[2] = from[2];
			to[3] = 255;
		}
	}
	Invalidate();
}

void QuickCut::EditorPreviewMinimap::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	Color surface = GetParentSurfaceColor();
	Rect area = GetLocalBounds();
	Color back = Rendering::Compose(palette.solidBackgroundSecondary.WithAlpha(235), surface);
	graphics.FillRoundedRectangle(back, area, 5.0f);
	graphics.DrawRoundedRectangle(Rendering::Compose(palette.controlStrokeSecondary, back), area.Inflate(-0.5f, -0.5f), 5.0f, 1.0f);

	Rect image = GetImageBounds();
	graphics.FillRectangle(Color::FromArgb(255, 18, 18, 18), image);
	if (thumbnail.empty() == false && thumbnailWidth > 0 && thumbnailHeight > 0)
	{
		Gdiplus::Bitmap bitmap(thumbnailWidth, thumbnailHeight, thumbnailWidth * 4, PixelFormat32bppRGB, thumbnail.data());
		graphics.DrawVideo(&bitmap, image);
	}

	/* The blue part is what the player shows now. */
	float shownWidth = std::min(image.width, std::max(4.0f, viewport.width * image.width));
	float shownHeight = std::min(image.height, std::max(4.0f, viewport.height * image.height));
	Rect shown(image.x + viewport.x * image.width, image.y + viewport.y * image.height, shownWidth, shownHeight);
	shown.x = std::min(shown.x, image.Right() - shown.width);
	shown.y = std::min(shown.y, image.Bottom() - shown.height);
	graphics.FillRectangle(Color::FromArgb(150, 46, 146, 255), shown);
	graphics.DrawRoundedRectangle(Color::FromArgb(255, 96, 190, 255), shown, 1.5f, 1.6f);
}

void QuickCut::EditorPreviewMinimap::MoveViewportTo(Point point)
{
	if (onViewportMoved == nullptr)
		return;
	Rect image = GetImageBounds();
	float x = std::max(0.0f, std::min(1.0f, (point.x - image.x) / std::max(1.0f, image.width)));
	float y = std::max(0.0f, std::min(1.0f, (point.y - image.y) / std::max(1.0f, image.height)));
	onViewportMoved(x, y);
}

void QuickCut::EditorPreviewMinimap::OnMouseMove(const MouseEventArgs& e)
{
	if (isDragging)
		MoveViewportTo(e.location);
}

bool QuickCut::EditorPreviewMinimap::OnMouseDown(const MouseEventArgs& e)
{
	if (e.button != 1)
		return false;
	isDragging = true;
	MoveViewportTo(e.location);
	return true;
}

void QuickCut::EditorPreviewMinimap::OnMouseUp(const MouseEventArgs&)
{
	isDragging = false;
	Invalidate();
}

void QuickCut::EditorPreviewMinimap::OnCaptureLost()
{
	isDragging = false;
	Control::OnCaptureLost();
}
