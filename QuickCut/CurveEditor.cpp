#include "CurveEditor.h"

#include <algorithm>
#include <cmath>

#include "Controls/Selection.h"
#include "Core/Animator.h"
#include "Core/Window.h"
#include "Language.h"






namespace QuickCut
{
	struct ReadyCurve
	{
		const wchar_t* name;
		EasingCurve curve;
	};

	static const ReadyCurve readyCurves[] =
	{
		{ L"Even", { 1.0f / 3.0f, 1.0f / 3.0f, 2.0f / 3.0f, 2.0f / 3.0f } },
		{ L"Slow start", { 0.55f, 0.0f, 1.0f, 0.45f } },
		{ L"Slow end", { 0.0f, 0.55f, 0.45f, 1.0f } },
		{ L"Slow start and end", { 0.65f, 0.0f, 0.35f, 1.0f } },
		{ L"Fast in the middle", { 0.9f, 0.0f, 0.1f, 1.0f } },
		{ L"Beyond the goal and back", { 0.34f, 1.5f, 0.64f, 1.0f } },
	};
	static constexpr int readyCurveCount = (int)(sizeof(readyCurves) / sizeof(readyCurves[0]));
}




QuickCut::EditorCurvePopup::EditorCurvePopup(const std::vector<CurveChoice>& choices) : choices(choices)
{
	navigatesParts = true;
	isMirroredByFlow = false; // Time runs from left to right in every language.
	padding = 14.0f;
	box = Add(std::make_unique<ComboBox>());
	box->accessibleName = Tr(L"Curve");
	std::vector<std::wstring> names;
	for (const CurveChoice& choice : choices)
		names.push_back(choice.name);
	box->SetItems(names);
	box->SetSelectedIndex(0, false);
	box->SetEnabled(choices.size() > 1);
	box->SetBounds(ContentLeft(), ContentTop(), contentWidth, 32.0f);
	box->onSelectedIndexChanged = [this]()
	{
		selected = std::max(0, std::min((int)this->choices.size() - 1, box->GetSelectedIndex()));
		isChangeStarted = false;
		Invalidate();
	};
	SetBounds(0.0f, 0.0f, ContentLeft() * 2.0f + contentWidth, GetBallTrack().Bottom() + ContentTop());
	startTime = GetTickCount64();
	Animator::Subscribe(this, [this]() { InvalidateArea(GetBallTrack().Inflate(8.0f, 4.0f)); });
}

QuickCut::EditorCurvePopup::~EditorCurvePopup()
{
	Animator::Unsubscribe(this);
}

LightWinUI3::Rect QuickCut::EditorCurvePopup::GetChart() const
{
	return Rect(ContentLeft(), ContentTop() + 42.0f, contentWidth, chartHeight);
}

LightWinUI3::Rect QuickCut::EditorCurvePopup::GetTile(int index) const
{
	float gap = (contentWidth - readyCurveCount * tileSize) / (readyCurveCount - 1);
	return Rect(ContentLeft() + index * (tileSize + gap), GetChart().Bottom() + 10.0f, tileSize, tileSize);
}

LightWinUI3::Rect QuickCut::EditorCurvePopup::GetBallTrack() const
{
	return Rect(ContentLeft() + 8.0f, GetTile(0).Bottom() + 10.0f, contentWidth - 16.0f, 18.0f);
}

LightWinUI3::Point QuickCut::EditorCurvePopup::ToChart(float x, float y) const
{
	Rect chart = GetChart();
	return Point(chart.x + 14.0f + (chart.width - 28.0f) * x, chart.Bottom() - chart.height * (y - lowest) / (1.0f - lowest * 2.0f));
}

LightWinUI3::Point QuickCut::EditorCurvePopup::GetHandle(int index) const
{
	const EasingCurve& curve = choices[(size_t)selected].curve;
	return index == 0 ? ToChart(curve.x1, curve.y1) : ToChart(curve.x2, curve.y2);
}

int QuickCut::EditorCurvePopup::HandleAt(Point point) const
{
	int best = -1;
	float distance = 14.0f;
	for (int i = 0; i < 2; i++)
	{
		Point handle = GetHandle(i);
		float length = std::hypot(point.x - handle.x, point.y - handle.y);
		if (length < distance)
		{
			distance = length;
			best = i;
		}
	}
	return best;
}

int QuickCut::EditorCurvePopup::TileAt(Point point) const
{
	for (int i = 0; i < readyCurveCount; i++)
	{
		if (GetTile(i).Contains(point))
			return i;
	}
	return -1;
}

void QuickCut::EditorCurvePopup::SetCurve(const EasingCurve& curve, bool isDone)
{
	CurveChoice& choice = choices[(size_t)selected];
	choice.curve = curve;
	if (choice.property < 0)
	{
		for (CurveChoice& other : choices)
			other.curve = curve;
	}
	if (onCurveChanged)
		onCurveChanged(choice.property, curve, isChangeStarted == false, isDone);
	isChangeStarted = isDone == false;
	Invalidate();
}




void QuickCut::EditorCurvePopup::OnPaint(Graphics& graphics)
{
	Popup::OnPaint(graphics);
	const Palette& palette = GetPalette();
	Color surface = GetBackgroundColor();
	Rect chart = GetChart();
	Color fill = Rendering::Compose(palette.solidBackgroundBase, surface);
	Color line = Rendering::Compose(palette.controlStrongStrokeDisabled.WithAlphaFactor(0.6f), fill);
	graphics.FillRoundedRectangle(fill, chart, 4.0f);

	/* The square from the first keyframe to the second one, the rest is for going beyond them. */
	Point start = ToChart(0.0f, 0.0f);
	Point end = ToChart(1.0f, 1.0f);
	for (int i = 0; i <= 4; i++)
	{
		graphics.FillRectangle(line, Rect(start.x + (end.x - start.x) * i / 4.0f, end.y, 1.0f, start.y - end.y));
		graphics.FillRectangle(line, Rect(start.x, end.y + (start.y - end.y) * i / 4.0f, end.x - start.x, 1.0f));
	}

	const EasingCurve& curve = choices[(size_t)selected].curve;
	graphics.PushClip(chart);
	std::vector<Point> points;
	for (int i = 0; i <= 80; i++)
		points.push_back(ToChart(i / 80.0f, curve.GetValue(i / 80.0f)));
	Color handleLine = Rendering::Compose(palette.textTertiary, fill);
	graphics.DrawLine(handleLine, start, GetHandle(0), 1.2f, true);
	graphics.DrawLine(handleLine, end, GetHandle(1), 1.2f, true);
	graphics.DrawLines(palette.accentDefault, points, 2.2f);
	graphics.PopClip();
	Color strong = Rendering::Compose(palette.textPrimary, fill);
	for (const Point& corner : { start, end })
		PaintDiamond(graphics, corner, strong);
	for (int i = 0; i < 2; i++)
	{
		bool isHot = hotHandle == i || draggedHandle == i;
		graphics.FillCircle(palette.accentDefault, GetHandle(i), isHot ? 7.5f : 6.0f);
		graphics.FillCircle(fill, GetHandle(i), isHot ? 4.0f : 3.0f);
	}

	for (int i = 0; i < readyCurveCount; i++)
	{
		Rect tile = GetTile(i);
		Color tileFill = Rendering::Compose(hotTile == i ? palette.controlFillSecondary : palette.controlFillDefault, surface);
		graphics.FillRoundedRectangle(tileFill, tile, 4.0f);
		if (readyCurves[i].curve == curve)
			graphics.DrawRoundedRectangle(palette.accentDefault, tile, 4.0f, 1.5f);
		std::vector<Point> shape;
		for (int x = 0; x <= 24; x++)
			shape.push_back(Point(tile.x + 8.0f + (tile.width - 16.0f) * x / 24.0f, tile.Bottom() - 10.0f - (tile.height - 20.0f) * readyCurves[i].curve.GetValue(x / 24.0f)));
		graphics.DrawLines(Rendering::Compose(palette.textPrimary, tileFill), shape, 1.6f);
	}

	/* It waits a moment at both ends. */
	Rect track = GetBallTrack();
	float time = (float)((GetTickCount64() - startTime) % 2000) / 1000.0f;
	float place = curve.GetValue(std::max(0.0f, std::min(1.0f, (time - 0.25f) / 1.2f)));
	float middle = track.y + track.height * 0.5f;
	graphics.PushClip(Rect(shadowMargin, track.y, bounds.width - shadowMargin * 2.0f, track.height));
	graphics.FillRoundedRectangle(Rendering::Compose(palette.controlStrongFillDisabled, surface), Rect(track.x, middle - 1.0f, track.width, 2.0f), 1.0f);
	graphics.FillCircle(palette.accentDefault, Point(track.x + track.width * 0.12f + track.width * 0.76f * place, middle), 7.0f);
	graphics.PopClip();
}

void QuickCut::EditorCurvePopup::PaintDiamond(Graphics& graphics, Point center, Color color)
{
	graphics.FillPolygon(color, { Point(center.x, center.y - 5.0f), Point(center.x + 5.0f, center.y), Point(center.x, center.y + 5.0f), Point(center.x - 5.0f, center.y) });
}

void QuickCut::EditorCurvePopup::OnMouseMove(const MouseEventArgs& e)
{
	if (draggedHandle >= 0)
	{
		Rect chart = GetChart();
		float x = std::max(0.0f, std::min(1.0f, (e.location.x - chart.x - 14.0f) / (chart.width - 28.0f)));
		float y = lowest + (chart.Bottom() - e.location.y) / chart.height * (1.0f - lowest * 2.0f);
		y = std::max(lowest + 0.02f, std::min(1.0f - lowest - 0.02f, y));

		/* The heights of the two keyframes are easy to find. */
		if (std::fabs(y) < 0.035f)
			y = 0.0f;
		else if (std::fabs(y - 1.0f) < 0.035f)
			y = 1.0f;
		EasingCurve curve = choices[(size_t)selected].curve;
		(draggedHandle == 0 ? curve.x1 : curve.x2) = x;
		(draggedHandle == 0 ? curve.y1 : curve.y2) = y;
		SetCurve(curve, false);
		return;
	}

	int handle = HandleAt(e.location);
	int tile = TileAt(e.location);
	if (handle != hotHandle || tile != hotTile)
		Invalidate();
	hotHandle = handle;
	hotTile = tile;
	cursor = handle >= 0 || tile >= 0 ? CursorType::Hand : CursorType::Arrow;
	toolTipText = tile >= 0 ? Tr(readyCurves[tile].name) : handle >= 0 ? Tr(L"Drag to change the movement") : L"";
}

void QuickCut::EditorCurvePopup::OnMouseLeave()
{
	hotHandle = -1;
	hotTile = -1;
	Invalidate();
}

bool QuickCut::EditorCurvePopup::OnMouseDown(const MouseEventArgs& e)
{
	if (e.button != 1)
		return false;

	draggedHandle = HandleAt(e.location);
	int tile = TileAt(e.location);
	if (tile >= 0)
	{
		startTime = GetTickCount64();
		SetCurve(readyCurves[tile].curve, true);
	}
	return true;
}

void QuickCut::EditorCurvePopup::OnMouseUp(const MouseEventArgs&)
{
	OnCaptureLost();
}

void QuickCut::EditorCurvePopup::OnCaptureLost()
{
	if (draggedHandle >= 0 && isChangeStarted)
		SetCurve(choices[(size_t)selected].curve, true);
	draggedHandle = -1;
	Invalidate();
}

int QuickCut::EditorCurvePopup::GetAccessiblePartCount() const
{
	return readyCurveCount;
}

void QuickCut::EditorCurvePopup::DescribePart(int part, AccessibleElement& element) const
{
	element.role = AccessibleRole::ListItem;
	element.canClick = true;
	element.name = Tr(readyCurves[part].name);
	element.bounds = GetTile(part);
}
