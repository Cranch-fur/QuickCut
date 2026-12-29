#include "EditorLibrary.h"

#include "Core/Accessibility.h"
#include "Core/Animator.h"
#include "Core/Window.h"
#include "PropertyList.h"

#include <algorithm>
#include <cmath>
#include <cwctype>






static std::wstring ToLowerCase(std::wstring text)
{
	if (text.empty() == false)
		CharLowerBuffW(text.data(), (DWORD)text.size());
	return text;
}

bool QuickCut::IsLibraryNameFound(const std::wstring& name, const std::wstring& originalName, const std::wstring& search)
{
	std::wstring shown = ToLowerCase(name);
	std::wstring original = ToLowerCase(originalName);
	size_t position = 0;
	while (position < search.size())
	{
		while (position < search.size() && std::iswspace(search[position]) != 0)
			position++;
		size_t start = position;
		while (position < search.size() && std::iswspace(search[position]) == 0)
			position++;
		if (position == start)
			continue;

		std::wstring word = ToLowerCase(search.substr(start, position - start));
		if (shown.find(word) == std::wstring::npos && (original.empty() || original.find(word) == std::wstring::npos))
			return false;
	}
	return true;
}

static std::wstring FormatSeconds(double seconds)
{
	wchar_t buffer[32] = {};
	swprintf(buffer, 32, L"%02d:%04.1f", (int)(seconds / 60.0), std::fmod(seconds, 60.0));
	return buffer;
}

std::set<int> QuickCut::GetFavoriteIds(const std::vector<std::wstring>& favorites, const std::wstring& kind)
{
	std::set<int> ids;
	if (kind.empty())
		return ids;

	for (const std::wstring& name : favorites)
	{
		if (name.size() <= kind.size() || name.compare(0, kind.size(), kind) != 0)
			continue;
		int id = 0;
		bool isNumber = true;
		for (size_t i = kind.size(); i < name.size() && isNumber; i++)
		{
			if (name[i] < L'0' || name[i] > L'9')
			{
				isNumber = false;
				break;
			}
			id = id * 10 + (name[i] - L'0');
			isNumber = id <= 1000000;
		}
		if (isNumber)
			ids.insert(id);
	}
	return ids;
}




QuickCut::EditorScrollView::EditorScrollView()
{
	showsHover = false;
	scrollBar = Add(std::make_unique<ScrollBar>());
	scrollBar->focusable = false;
	scrollBar->visible = false;
	scrollBar->onValueChanged = [this]()
	{
		scrollY = (float)scrollBar->GetValue();
		OnScrolled();
		Invalidate();
	};
}

void QuickCut::EditorScrollView::OnScrolled()
{
}

void QuickCut::EditorScrollView::SetScroll(float value)
{
	scrollY = value;
	UpdateScroll();
	OnScrolled();
	Invalidate();
}

/* Has to be called when the content or the size of the control has changed. */
void QuickCut::EditorScrollView::UpdateScroll()
{
	float maximum = std::max(0.0f, contentHeight - bounds.height);
	scrollY = std::max(0.0f, std::min(maximum, scrollY));
	scrollBar->visible = maximum > 0.5f;
	if (scrollBar->visible == false)
		return;

	std::function<void()> handler = std::move(scrollBar->onValueChanged);
	scrollBar->onValueChanged = nullptr;
	scrollBar->SetBounds(bounds.width - 16.0f, 0.0f, 16.0f, bounds.height);
	scrollBar->SetState(0, (int)std::ceil(contentHeight), (int)bounds.height, (int)std::lround(scrollY));
	scrollBar->onValueChanged = std::move(handler);
}

void QuickCut::EditorScrollView::ShowRange(float top, float bottom)
{
	if (top < scrollY)
		SetScroll(top);
	else if (bottom > scrollY + bounds.height)
		SetScroll(bottom - bounds.height);
}

bool QuickCut::EditorScrollView::OnMouseWheel(const MouseEventArgs& e)
{
	float previous = scrollY;
	SetScroll(scrollY - (e.wheelDelta > 0 ? 64.0f : -64.0f));
	return scrollY != previous;
}




QuickCut::EditorLibraryGrid::EditorLibraryGrid()
{
	focusable = true;
	cursor = CursorType::Hand;
}

QuickCut::EditorLibraryGrid::~EditorLibraryGrid()
{
	Animator::Unsubscribe(this);
}

/* A tile plays while the pointer is above it. */
void QuickCut::EditorLibraryGrid::UpdateAnimation()
{
	bool isMoving = hotTile >= 0 && hotTile < (int)shownTiles.size() && tiles[(size_t)shownTiles[(size_t)hotTile]].animate != nullptr;
	if (isMoving == Animator::IsSubscribed(this))
		return;

	if (isMoving)
		Animator::Subscribe(this, [this]() { Invalidate(); });
	else
		Animator::Unsubscribe(this);
}

void QuickCut::EditorLibraryGrid::SetTiles(std::vector<LibraryTile> newTiles)
{
	tiles = std::move(newTiles);
	focusedTile = 0;
	hotTile = -1;
	pressedTile = -1;
	if (isDragging)
	{
		isDragging = false;
		UpdateDragPreview();
	}
	scrollY = 0.0f;
	UpdateTiles();
}

void QuickCut::EditorLibraryGrid::SetSearch(const std::wstring& text)
{
	if (searchText == text)
		return;

	searchText = text;
	focusedTile = 0;
	pressedTile = -1;
	scrollY = 0.0f;
	UpdateTiles();
}

void QuickCut::EditorLibraryGrid::SetChecked(const std::function<bool(int)>& isChecked)
{
	for (LibraryTile& tile : tiles)
		tile.isChecked = isChecked(tile.id);
	Invalidate();
}

void QuickCut::EditorLibraryGrid::UpdateTiles()
{
	shownTiles.clear();
	for (int i = 0; i < (int)tiles.size(); i++)
	{
		if (searchText.empty() || IsLibraryNameFound(tiles[i].name, tiles[i].searchName, searchText))
			shownTiles.push_back(i);
	}
	focusedTile = std::max(0, std::min((int)shownTiles.size() - 1, focusedTile));

	float room = std::max(40.0f, bounds.width - scrollBarRoom);
	columnCount = std::max(1, (int)(room / minimumTileWidth));
	tileWidth = std::floor(room / columnCount);
	tileHeight = std::round((tileWidth - 12.0f) * pictureRatio) + 34.0f;
	contentHeight = ((int)shownTiles.size() + columnCount - 1) / columnCount * tileHeight + 4.0f;
	hotTile = -1;
	UpdateAnimation();
	UpdateScroll();
	Invalidate();
}

LightWinUI3::Rect QuickCut::EditorLibraryGrid::GetTileBounds(int position) const
{
	return Rect((position % columnCount) * tileWidth, (position / columnCount) * tileHeight - scrollY, tileWidth, tileHeight);
}

LightWinUI3::Rect QuickCut::EditorLibraryGrid::GetPictureBounds(const Rect& tile) const
{
	return Rect(tile.x + 6.0f, tile.y + 6.0f, tile.width - 12.0f, tile.height - 34.0f);
}

LightWinUI3::Rect QuickCut::EditorLibraryGrid::GetAddBounds(const Rect& tile) const
{
	Rect picture = GetPictureBounds(tile);
	return Rect(picture.Right() - 26.0f, picture.Bottom() - 26.0f, 22.0f, 22.0f);
}

LightWinUI3::Rect QuickCut::EditorLibraryGrid::GetStarBounds(const Rect& tile) const
{
	Rect picture = GetPictureBounds(tile);
	return Rect(picture.Right() - 25.0f, picture.y + 3.0f, 22.0f, 22.0f);
}

int QuickCut::EditorLibraryGrid::TileAt(Point point) const
{
	if (point.x < 0.0f || point.y < 0.0f || point.y >= bounds.height || tileWidth <= 0.0f || tileHeight <= 0.0f)
		return -1;

	int column = (int)std::floor(point.x / tileWidth);
	int row = (int)std::floor((point.y + scrollY) / tileHeight);
	if (column < 0 || column >= columnCount || row < 0)
		return -1;
	int position = row * columnCount + column;
	return position < (int)shownTiles.size() && GetTileBounds(position).Contains(point) ? position : -1;
}

void QuickCut::EditorLibraryGrid::OnScrolled()
{
	hotTile = -1;
	UpdateAnimation();
}

void QuickCut::EditorLibraryGrid::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	Color surface = GetParentSurfaceColor();
	Font font = Typography::GetFont(TextStyle::Caption);
	graphics.PushClip(GetLocalBounds());

	int count = (int)shownTiles.size();
	int firstRow = count > 0 ? std::max(0, (int)std::floor(scrollY / tileHeight)) : 0;
	int lastRow = count > 0 ? std::min((count + columnCount - 1) / columnCount - 1, (int)std::floor((scrollY + this->bounds.height) / tileHeight)) : -1;
	for (int i = firstRow * columnCount; i < std::min(count, (lastRow + 1) * columnCount); i++)
	{
		Rect bounds = GetTileBounds(i);

		const LibraryTile& tile = tiles[(size_t)shownTiles[i]];
		Rect frame = bounds.Inflate(-1.0f, -1.0f);
		Color fill = Rendering::GetItemFill(tile.isChecked, i == hotTile, i == pressedTile && i == hotTile, true);
		graphics.FillRoundedRectangle(fill, frame, 6.0f);
		Color background = Rendering::Compose(fill, surface);

		Rect picture = GetPictureBounds(bounds);
		Color pictureBackground = Rendering::Compose(palette.controlFillSecondary, background);
		Gdiplus::GraphicsPath path;
		Rendering::CreateRoundedRectanglePath(picture, 5.0f, path);
		graphics.PushClip(path);
		graphics.FillRectangle(pictureBackground, picture);
		if (i == hotTile && tile.hoverPaint)
			graphics.DrawUpright(picture, [&]() { tile.hoverPaint(graphics, picture); });
		else if (tile.animate && i == hotTile)
			graphics.DrawUpright(picture, [&]() { tile.animate(graphics, picture, (float)(GetTickCount64() - hoverStart) / 1000.0f); });
		else if (tile.paint)
			graphics.DrawUpright(picture, [&]() { tile.paint(graphics, picture, pictureBackground); });
		else if (tile.picture != nullptr)
			graphics.DrawImage(tile.picture.get(), picture);

		if (tile.badge.empty() == false)
		{
			float width = std::ceil(Graphics::MeasureText(tile.badge, font).width) + 8.0f;
			/* The star is in the right corner, so the badge takes the left one. */
			float badgeX = hasFavorites ? picture.x + 4.0f : picture.Right() - width - 4.0f;
			Rect badge(badgeX, picture.y + 4.0f, width, 17.0f);
			TextFormat centered;
			centered.horizontal = TextHorizontalAlignment::Center;
			graphics.FillRoundedRectangle(Color::FromArgb(170, 0, 0, 0), badge, 3.0f);
			graphics.DrawText(tile.badge, font, badge, Color::FromArgb(255, 255, 255, 255), centered);
		}

		if (tile.id == activeId)
		{
			Point center(picture.x + picture.width * 0.5f, picture.y + picture.height * 0.5f);
			graphics.FillCircle(Color::FromArgb(170, 0, 0, 0), center, 14.0f);
			graphics.FillRectangle(Color::FromArgb(255, 255, 255, 255), Rect(center.x - 5.0f, center.y - 5.0f, 10.0f, 10.0f));
		}
		graphics.PopClip();

		if (tile.isChecked)
			graphics.DrawRoundedRectangle(palette.accentDefault, picture, 5.0f, 2.0f);

		if (hasAddButton && i == hotTile)
		{
			Rect add = GetAddBounds(bounds);
			Point center(add.x + add.width * 0.5f, add.y + add.height * 0.5f);
			graphics.FillCircle(isAddHot ? palette.accentSecondary : palette.accentDefault, center, 11.0f);
			graphics.DrawLine(palette.textOnAccentPrimary, Point(center.x - 5.0f, center.y), Point(center.x + 5.0f, center.y), 1.6f, true);
			graphics.DrawLine(palette.textOnAccentPrimary, Point(center.x, center.y - 5.0f), Point(center.x, center.y + 5.0f), 1.6f, true);
		}

		if (hasFavorites && (tile.isFavorite || i == hotTile))
		{
			Rect star = GetStarBounds(bounds);
			Point center(star.x + star.width * 0.5f, star.y + star.height * 0.5f);
			Gdiplus::PointF points[10];
			for (int point = 0; point < 10; point++)
			{
				float angle = (point * 36.0f - 90.0f) * 3.14159265f / 180.0f;
				float radius = point % 2 == 0 ? 6.5f : 2.9f;
				points[point] = Gdiplus::PointF(center.x + std::cos(angle) * radius, center.y + 0.5f + std::sin(angle) * radius);
			}
			Gdiplus::GraphicsPath shape;
			shape.AddPolygon(points, 10);
			graphics.FillCircle(Color::FromArgb(i == hotTile && isStarHot ? 200 : 140, 0, 0, 0), center, 11.0f);
			Gdiplus::SolidBrush gold(Gdiplus::Color(255, 255, 200, 40));
			Gdiplus::Pen white(Gdiplus::Color(255, 255, 255, 255), 1.2f);
			if (tile.isFavorite)
				graphics.Native()->FillPath(&gold, &shape);
			else
				graphics.Native()->DrawPath(&white, &shape);
		}

		if (IsFocusVisible() && i == focusedTile)
			graphics.DrawRoundedRectangle(palette.focusStrokeOuter, frame, 6.0f, 2.0f);

		TextFormat format;
		format.horizontal = TextHorizontalAlignment::Center;
		Color color = tile.isChecked || i == hotTile ? palette.textPrimary : palette.textSecondary;
		graphics.DrawText(tile.name, font, Rect(picture.x, picture.Bottom() + 4.0f, picture.width, 18.0f), Rendering::Compose(color, background), background, format);
	}

	if (shownTiles.empty())
	{
		TextFormat format;
		format.horizontal = TextHorizontalAlignment::Center;
		graphics.DrawText(Tr(L"Nothing found"), font, Rect(0.0f, 24.0f, this->bounds.width, 24.0f), Rendering::Compose(palette.textSecondary, surface), surface, format);
	}

	graphics.PopClip();
}

/* The dragged tile is painted above the whole window, so it stays in sight over the timeline too. */
void QuickCut::EditorLibraryGrid::UpdateDragPreview()
{
	Window* window = GetWindow();
	if (window == nullptr)
		return;
	if (isDragging == false || pressedTile < 0 || pressedTile >= (int)shownTiles.size())
	{
		window->ClearDragPreview();
		return;
	}

	LibraryTile tile = tiles[(size_t)shownTiles[(size_t)pressedTile]];
	float width = tileWidth;
	float height = tileHeight;
	const Palette& palette = GetPalette();
	Color surface = GetParentSurfaceColor();
	Color fill = Rendering::Compose(palette.controlFillSecondary, surface).WithAlpha(240);
	Color background = Rendering::Compose(fill, surface);
	Color pictureFill = Rendering::Compose(palette.controlFillSecondary, background);
	Color accent = palette.accentDefault;
	Color textColor = Rendering::Compose(palette.textPrimary, background);
	window->SetDragPreview([tile, width, height, fill, background, pictureFill, accent, textColor](Graphics& graphics, Point point)
	{
		Rect ghost(point.x - width * 0.5f, point.y - height * 0.5f, width, height);
		Font font = Typography::GetFont(TextStyle::Caption);
		graphics.FillRoundedRectangle(Color::FromArgb(80, 0, 0, 0), Rect(ghost.x + 3.0f, ghost.y + 5.0f, ghost.width, ghost.height), 7.0f);
		graphics.FillRoundedRectangle(fill, ghost, 6.0f);
		graphics.DrawRoundedRectangle(accent, ghost, 6.0f, 1.5f);
		Rect picture(ghost.x + 6.0f, ghost.y + 6.0f, ghost.width - 12.0f, ghost.height - 34.0f);
		Gdiplus::GraphicsPath path;
		Rendering::CreateRoundedRectanglePath(picture, 5.0f, path);
		graphics.PushClip(path);
		graphics.FillRectangle(pictureFill, picture);
		if (tile.paint)
			graphics.DrawUpright(picture, [&]() { tile.paint(graphics, picture, background); });
		else if (tile.picture != nullptr)
			graphics.DrawImage(tile.picture.get(), picture);
		graphics.PopClip();
		TextFormat format;
		format.horizontal = TextHorizontalAlignment::Center;
		graphics.DrawText(tile.name, font, Rect(picture.x, picture.Bottom() + 4.0f, picture.width, 18.0f), textColor, background, format);
	}, LocalToWindow(dragPoint));
}

void QuickCut::EditorLibraryGrid::OnBoundsChanged()
{
	UpdateTiles();
}

void QuickCut::EditorLibraryGrid::OnMouseMove(const MouseEventArgs& e)
{
	/* A tile that's pulled away is dragged to its place, for example a transition to a cut of the timeline. */
	if (pressedTile >= 0 && pressedTile < (int)shownTiles.size() && canDragTiles && onTileDragged)
	{
		if (isDragging || std::hypot(e.location.x - pressPoint.x, e.location.y - pressPoint.y) > 6.0f)
		{
			if (isDragging == false)
			{
				isDragging = true;
				hotTile = -1;
				UpdateAnimation();
				toolTipText.clear();
			}
			dragPoint = e.location;
			UpdateDragPreview();
			onTileDragged(tiles[(size_t)shownTiles[(size_t)pressedTile]].id, LocalToWindow(e.location), false);
			Invalidate();
			return;
		}
	}

	int tile = TileAt(e.location);
	bool isOnAdd = hasAddButton && tile >= 0 && GetAddBounds(GetTileBounds(tile)).Contains(e.location);
	bool isOnStar = hasFavorites && tile >= 0 && GetStarBounds(GetTileBounds(tile)).Contains(e.location);
	if (tile == hotTile && isOnAdd == isAddHot && isOnStar == isStarHot)
		return;

	if (tile != hotTile)
		hoverStart = GetTickCount64();
	hotTile = tile;
	UpdateAnimation();
	isAddHot = isOnAdd;
	isStarHot = isOnStar;
	toolTipText = tile < 0 ? L"" : isOnStar ? Tr(tiles[(size_t)shownTiles[tile]].isFavorite ? L"Remove from the favorites" : L"Add to the favorites") : tiles[(size_t)shownTiles[tile]].name + (canDragTiles ? L". " + Tr(dragHint.empty() ? L"Drag it to the timeline." : dragHint.c_str()) : L"");
	Invalidate();
}

void QuickCut::EditorLibraryGrid::OnMouseLeave()
{
	if (isDragging)
		return;

	hotTile = -1;
	UpdateAnimation();
	isAddHot = false;
	toolTipText.clear();
	Invalidate();
}

bool QuickCut::EditorLibraryGrid::OnMouseDown(const MouseEventArgs& e)
{
	if (e.button != 1)
		return false;

	pressedTile = TileAt(e.location);
	pressPoint = e.location;
	dragPoint = e.location;
	isDragging = false;
	if (pressedTile >= 0)
		focusedTile = pressedTile;
	Invalidate();
	return pressedTile >= 0;
}

void QuickCut::EditorLibraryGrid::OnMouseUp(const MouseEventArgs& e)
{
	if (isDragging)
	{
		int dragged = pressedTile;
		isDragging = false;
		pressedTile = -1;
		UpdateDragPreview();
		Invalidate();
		if (dragged >= 0 && dragged < (int)shownTiles.size() && onTileDragged)
			onTileDragged(tiles[(size_t)shownTiles[(size_t)dragged]].id, LocalToWindow(e.location), true);
		return;
	}

	int tile = pressedTile;
	pressedTile = -1;
	Invalidate();
	if (tile < 0 || tile != TileAt(e.location))
		return;

	int id = tiles[(size_t)shownTiles[tile]].id;
	if (hasFavorites && GetStarBounds(GetTileBounds(tile)).Contains(e.location))
	{
		bool isFavorite = tiles[(size_t)shownTiles[tile]].isFavorite == false;
		if (onFavoriteChanged)
			onFavoriteChanged(id, isFavorite);
		return;
	}
	if (hasAddButton && GetAddBounds(GetTileBounds(tile)).Contains(e.location) && onTileAdd)
		onTileAdd(id);
	else if (onTileClick)
		onTileClick(id);
}

void QuickCut::EditorLibraryGrid::OnCaptureLost()
{
	bool wasDragging = isDragging;
	isDragging = false;
	pressedTile = -1;
	UpdateDragPreview();
	Invalidate();
	if (wasDragging && onTileDragCanceled)
		onTileDragCanceled();
	Control::OnCaptureLost();
}

bool QuickCut::EditorLibraryGrid::OnContextMenu(Point windowPoint)
{
	int tile = TileAt(WindowToLocal(windowPoint));
	if (tile < 0 || onTileMenu == nullptr)
		return false;

	onTileMenu(tiles[(size_t)shownTiles[(size_t)tile]].id, windowPoint);
	return true;
}

void QuickCut::EditorLibraryGrid::OnDoubleClick(const MouseEventArgs& e)
{
	if (isDragging)
		return;

	int tile = TileAt(e.location);
	if (tile < 0 || hasAddButton == false || onTileAdd == nullptr || GetAddBounds(GetTileBounds(tile)).Contains(e.location) || (hasFavorites && GetStarBounds(GetTileBounds(tile)).Contains(e.location)))
		return;

	pressedTile = -1;
	onTileAdd(tiles[(size_t)shownTiles[tile]].id);
}

bool QuickCut::EditorLibraryGrid::OnKeyDown(const KeyEventArgs& e)
{
	if (shownTiles.empty() || e.control || e.alt)
		return false;

	int target = focusedTile;
	switch (e.virtualKey)
	{
		case VK_LEFT: target--; break;
		case VK_RIGHT: target++; break;
		case VK_UP: target -= columnCount; break;
		case VK_DOWN: target += columnCount; break;

		case VK_RETURN:
		{
			int id = tiles[(size_t)shownTiles[std::max(0, std::min((int)shownTiles.size() - 1, focusedTile))]].id;
			if (hasAddButton && onTileAdd)
				onTileAdd(id);
			else if (onTileClick)
				onTileClick(id);
			return true;
		}

		case 'F':
		{
			if (e.shift || hasFavorites == false || onFavoriteChanged == nullptr)
				return false;
			int tile = std::max(0, std::min((int)shownTiles.size() - 1, focusedTile));
			int id = tiles[(size_t)shownTiles[(size_t)tile]].id;
			bool isFavorite = tiles[(size_t)shownTiles[(size_t)tile]].isFavorite == false;
			float keptScroll = scrollY;
			onFavoriteChanged(id, isFavorite);
			if (window != nullptr)
				Accessibility::Announce(window, Tr(isFavorite ? L"Added to the favorites" : L"Removed from the favorites"));
			SetScroll(std::min(keptScroll, std::max(0.0f, contentHeight - bounds.height)));
			for (int i = 0; i < (int)shownTiles.size(); i++)
			{
				if (tiles[(size_t)shownTiles[(size_t)i]].id == id)
				{
					focusedTile = i;
					ShowRange(GetTileBounds(i).y + scrollY, GetTileBounds(i).Bottom() + scrollY);
					break;
				}
			}
			Invalidate();
			return true;
		}

		default:
			return false;
	}

	if (target < 0 || target >= (int)shownTiles.size())
		return true;

	focusedTile = target;
	ShowRange(GetTileBounds(target).y + scrollY, GetTileBounds(target).Bottom() + scrollY);
	Invalidate();
	return true;
}




QuickCut::EditorSliderList::EditorSliderList()
{
	focusable = true;
}

void QuickCut::EditorSliderList::SetRows(std::vector<SliderRow> newRows)
{
	bool isSameList = rows.size() == newRows.size();
	rows = std::move(newRows);
	contentHeight = rows.size() * rowHeight;
	if (isSameList == false)
		scrollY = 0.0f;
	focusedRow = std::max(0, std::min((int)rows.size() - 1, focusedRow));
	UpdateScroll();
	Invalidate();
}

void QuickCut::EditorSliderList::SetValue(int row, float value)
{
	if (row < 0 || row >= (int)rows.size())
		return;

	rows[(size_t)row].value = value;
	Invalidate();
}

int QuickCut::EditorSliderList::GetRowCount() const
{
	return (int)rows.size();
}

LightWinUI3::Rect QuickCut::EditorSliderList::GetRowBounds(int row) const
{
	return Rect(0.0f, row * rowHeight - scrollY, bounds.width - scrollBarRoom, rowHeight);
}

LightWinUI3::Rect QuickCut::EditorSliderList::GetTrackBounds(int row) const
{
	Rect bounds = GetRowBounds(row);
	return Rect(bounds.x + 8.0f, bounds.y + 30.0f, std::max(10.0f, bounds.width - 16.0f), 4.0f);
}

int QuickCut::EditorSliderList::RowAt(Point point) const
{
	int row = (int)std::floor((point.y + scrollY) / rowHeight);
	return row >= 0 && row < (int)rows.size() && point.x < bounds.width - scrollBarRoom ? row : -1;
}

void QuickCut::EditorSliderList::ChangeValue(int row, float value)
{
	SliderRow& slider = rows[(size_t)row];
	value = std::max(slider.minimum, std::min(slider.maximum, value));

	/* It's easy to come back to the middle or wherever the slider does nothing. */
	if (draggedRow >= 0 && std::fabs(value - slider.defaultValue) < (slider.maximum - slider.minimum) * 0.015f)
		value = slider.defaultValue;
	if (value == slider.value)
		return;

	slider.value = value;
	Invalidate();
	if (onValueChanged)
		onValueChanged(row, value);
}

void QuickCut::EditorSliderList::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	Color surface = GetParentSurfaceColor();
	Font font = Typography::GetFont(TextStyle::Caption);
	graphics.PushClip(GetLocalBounds());

	for (int i = 0; i < (int)rows.size(); i++)
	{
		Rect row = GetRowBounds(i);
		if (row.Bottom() < 0.0f || row.y > bounds.height)
			continue;

		const SliderRow& slider = rows[(size_t)i];
		TextFormat right;
		right.horizontal = TextHorizontalAlignment::Right;
		std::wstring value = slider.format ? slider.format(slider.value) : std::to_wstring((int)std::lround(slider.value));
		bool isChanged = std::fabs(slider.value - slider.defaultValue) > 0.0005f;
		float textRight = row.Right();
		if (slider.keyState >= 0)
		{
			float centerY = row.y + 13.0f;
			auto getColor = [&](bool isUsable) { return Rendering::Compose(isUsable ? palette.textSecondary : palette.textDisabled, surface); };
			Rendering::DrawChevron(graphics, Point(textRight - 35.0f, centerY), 7.0f, Rendering::ChevronDirection::Left, getColor(slider.hasPreviousKey), 1.3f);
			Rendering::DrawChevron(graphics, Point(textRight - 4.0f, centerY), 7.0f, Rendering::ChevronDirection::Right, getColor(slider.hasNextKey), 1.3f);
			PaintKeyframeMark(graphics, Point(textRight - 19.5f, centerY), 4.8f, slider.keyState == 0 ? getColor(true) : Rendering::Compose(palette.accentTextPrimary, surface), slider.keyState == 2);
			textRight -= 44.0f;
		}
		graphics.DrawText(slider.name, font, Rect(row.x + 2.0f, row.y + 4.0f, textRight - row.x - 56.0f, 18.0f), Rendering::Compose(palette.textSecondary, surface), surface);
		graphics.DrawText(value, font, Rect(textRight - 70.0f, row.y + 4.0f, 68.0f, 18.0f), Rendering::Compose(isChanged ? palette.textPrimary : palette.textTertiary, surface), surface, right);

		Rect track = GetTrackBounds(i);
		float range = std::max(0.0001f, slider.maximum - slider.minimum);
		float zeroX = track.x + track.width * (std::max(slider.minimum, std::min(slider.maximum, slider.minimum < 0.0f ? 0.0f : slider.minimum)) - slider.minimum) / range;
		float knobX = track.x + track.width * (slider.value - slider.minimum) / range;
		graphics.FillRoundedRectangle(Rendering::Compose(palette.controlStrongFillDefault.WithAlphaFactor(0.6f), surface), track, 2.0f);
		graphics.FillRoundedRectangle(palette.accentDefault, Rect(std::min(zeroX, knobX), track.y, std::fabs(knobX - zeroX), track.height), 2.0f);

		Point center(knobX, track.y + track.height * 0.5f);
		graphics.FillCircle(Rendering::Compose(palette.controlSolidFill, surface), center, 8.0f);
		graphics.DrawCircle(Rendering::Compose(palette.controlStrokeSecondary, surface), center, 8.0f, 1.0f);
		graphics.FillCircle(palette.accentDefault, center, i == draggedRow ? 4.0f : i == hotRow ? 5.5f : 5.0f);
		if (IsFocusVisible() && i == focusedRow)
			graphics.DrawRoundedRectangle(palette.focusStrokeOuter, row.Inflate(-1.0f, -1.0f), 4.0f, 2.0f);
	}

	graphics.PopClip();
}

void QuickCut::EditorSliderList::OnBoundsChanged()
{
	UpdateScroll();
}

void QuickCut::EditorSliderList::OnMouseMove(const MouseEventArgs& e)
{
	if (draggedRow >= 0)
	{
		Rect track = GetTrackBounds(draggedRow);
		const SliderRow& slider = rows[(size_t)draggedRow];
		ChangeValue(draggedRow, slider.minimum + (slider.maximum - slider.minimum) * (e.location.x - track.x) / track.width);
		return;
	}

	int row = RowAt(e.location);
	int keyPart = KeyPartAt(row, e.location);
	toolTipText = keyPart == 0 ? (rows[(size_t)row].keyState == 2 ? Tr(L"Remove the keyframe") : Tr(L"Add a keyframe")) : keyPart == -1 ? Tr(L"Previous keyframe") : keyPart == 1 ? Tr(L"Next keyframe") : L"";
	if (row == hotRow)
		return;

	hotRow = row;
	Invalidate();
}

void QuickCut::EditorSliderList::OnMouseLeave()
{
	hotRow = -1;
	Invalidate();
}

/* -1 and 1 for the arrows, 0 for the keyframe between them, 2 for nothing. */
int QuickCut::EditorSliderList::KeyPartAt(int row, Point point) const
{
	if (row < 0 || rows[(size_t)row].keyState < 0)
		return 2;

	Rect area = GetRowBounds(row);
	float x = point.x - area.Right() + 43.0f;
	if (point.y - area.y > 25.0f || x < 0.0f)
		return 2;
	return x < 14.0f ? -1 : x < 32.0f ? 0 : 1;
}

bool QuickCut::EditorSliderList::OnMouseDown(const MouseEventArgs& e)
{
	int row = RowAt(e.location);
	int keyPart = e.button == 1 ? KeyPartAt(row, e.location) : 2;
	if (keyPart == 0 && onKeyToggled)
	{
		onKeyToggled(row);
		return true;
	}
	if ((keyPart == -1 || keyPart == 1) && onKeyStep)
	{
		onKeyStep(row, keyPart);
		return true;
	}
	if (e.button != 1 || row < 0 || e.location.y < GetTrackBounds(row).y - 10.0f)
		return false;

	if (onChangeStarted)
		onChangeStarted();
	draggedRow = row;
	focusedRow = row;
	OnMouseMove(e);
	Invalidate();
	return true;
}

void QuickCut::EditorSliderList::OnMouseUp(const MouseEventArgs&)
{
	draggedRow = -1;
	Invalidate();
}

void QuickCut::EditorSliderList::OnCaptureLost()
{
	draggedRow = -1;
	Control::OnCaptureLost();
}

void QuickCut::EditorSliderList::OnDoubleClick(const MouseEventArgs& e)
{
	int row = RowAt(e.location);
	draggedRow = -1;
	if (KeyPartAt(row, e.location) != 2)
		OnMouseDown(e);
	else if (row >= 0)
		ChangeValue(row, rows[(size_t)row].defaultValue);
}

bool QuickCut::EditorSliderList::OnKeyDown(const KeyEventArgs& e)
{
	if (rows.empty() || e.control || e.alt)
		return false;

	const SliderRow& slider = rows[(size_t)focusedRow];
	float step = (slider.maximum - slider.minimum) / 100.0f;
	switch (e.virtualKey)
	{
		case VK_UP:
		case VK_DOWN:
			focusedRow = std::max(0, std::min((int)rows.size() - 1, focusedRow + (e.virtualKey == VK_UP ? -1 : 1)));
			ShowRange(focusedRow * rowHeight, (focusedRow + 1) * rowHeight);
			Invalidate();
			return true;

		case VK_LEFT:
		case VK_RIGHT:
			if (onChangeStarted)
				onChangeStarted();
			ChangeValue(focusedRow, slider.value + (e.virtualKey == VK_LEFT ? -step : step));
			return true;

		default:
			return false;
	}
}




QuickCut::EditorSubtitleList::EditorSubtitleList()
{
	focusable = true;
	navigatesParts = true;
	cursor = CursorType::Hand;
}

void QuickCut::EditorSubtitleList::SetItems(const std::vector<TimelineItem>& newItems, int newSelectedId)
{
	items.clear();
	for (const TimelineItem& item : newItems)
	{
		if (item.kind == TimelineItemKind::Subtitle)
			items.push_back(item);
	}
	std::stable_sort(items.begin(), items.end(), [](const TimelineItem& a, const TimelineItem& b) { return a.startSeconds < b.startSeconds; });

	contentHeight = items.size() * rowHeight;
	UpdateScroll();
	if (newSelectedId != selectedId)
	{
		selectedId = newSelectedId;
		for (int i = 0; i < (int)items.size(); i++)
		{
			if (items[(size_t)i].id == selectedId)
				ShowRange(i * rowHeight, (i + 1) * rowHeight);
		}
	}
	Invalidate();
}

int QuickCut::EditorSubtitleList::RowAt(Point point) const
{
	int row = (int)std::floor((point.y + scrollY) / rowHeight);
	return row >= 0 && row < (int)items.size() && point.x < bounds.width - scrollBarRoom ? row : -1;
}

void QuickCut::EditorSubtitleList::OnPaint(Graphics& graphics)
{
	const Palette& palette = GetPalette();
	Color surface = GetParentSurfaceColor();
	Font font = Typography::GetFont(TextStyle::Caption);
	graphics.PushClip(GetLocalBounds());

	if (items.empty())
	{
		TextFormat format;
		format.horizontal = TextHorizontalAlignment::Center;
		format.vertical = VerticalAlignment::Top;
		format.singleLine = false;
		graphics.DrawText(Tr(L"There are no subtitles yet. Add one at the playhead or import an SRT file."), font, Rect(12.0f, 20.0f, std::max(20.0f, bounds.width - 24.0f), 80.0f), Rendering::Compose(palette.textSecondary, surface), surface, format);
	}

	for (int i = 0; i < (int)items.size(); i++)
	{
		Rect row(0.0f, i * rowHeight - scrollY, bounds.width - scrollBarRoom, rowHeight);
		if (row.Bottom() < 0.0f || row.y > bounds.height)
			continue;

		const TimelineItem& item = items[(size_t)i];
		bool isSelected = item.id == selectedId;
		Color fill = Rendering::GetItemFill(isSelected, i == hotRow, i == pressedRow && i == hotRow, true);
		Rect frame = row.Inflate(0.0f, -1.0f);
		graphics.FillRoundedRectangle(fill, frame, 4.0f);
		if (isSelected)
			Rendering::DrawSelectionIndicator(graphics, frame, true, 1.0f);

		Color background = Rendering::Compose(fill, surface);
		std::wstring text = item.text;
		std::replace(text.begin(), text.end(), L'\n', L' ');
		graphics.DrawText(FormatSeconds(item.startSeconds) + L" \u2013 " + FormatSeconds(item.GetEndSeconds()), font, Rect(12.0f, row.y + 5.0f, row.width - 20.0f, 18.0f), Rendering::Compose(palette.textTertiary, background), background);
		graphics.DrawText(text, font, Rect(12.0f, row.y + 24.0f, row.width - 20.0f, 18.0f), Rendering::Compose(palette.textPrimary, background), background);
	}

	graphics.PopClip();
}

void QuickCut::EditorSubtitleList::OnBoundsChanged()
{
	UpdateScroll();
}

void QuickCut::EditorSubtitleList::OnMouseMove(const MouseEventArgs& e)
{
	hotRow = RowAt(e.location);
	Invalidate();
}

void QuickCut::EditorSubtitleList::OnMouseLeave()
{
	hotRow = -1;
	Invalidate();
}

bool QuickCut::EditorSubtitleList::OnMouseDown(const MouseEventArgs& e)
{
	pressedRow = e.button == 1 ? RowAt(e.location) : -1;
	Invalidate();
	return pressedRow >= 0;
}

void QuickCut::EditorSubtitleList::OnMouseUp(const MouseEventArgs& e)
{
	int row = pressedRow;
	pressedRow = -1;
	Invalidate();
	if (row >= 0 && row == RowAt(e.location) && onSelected)
		onSelected(items[(size_t)row].id);
}




QuickCut::EditorItemsLayer::EditorItemsLayer()
{
	showsHover = false;
	isMirroredByFlow = false; // It lies on the picture, and that one isn't mirrored either.
}

void QuickCut::EditorItemsLayer::SetItems(const std::vector<TimelineItem>& newItems, int newSelectedId)
{
	sourceItems = newItems;
	selectedId = newSelectedId;
	SetTime(seconds);
}

void QuickCut::EditorItemsLayer::SetTime(double newSeconds)
{
	seconds = newSeconds;
	bool hadItems = items.empty() == false;
	items.clear();
	for (const TimelineItem& item : sourceItems)
	{
		if (item.IsVisual() && item.IsActiveAt(seconds))
			items.push_back(item.At(seconds));
	}
	if (hadItems || items.empty() == false)
		Invalidate();
}

void QuickCut::EditorItemsLayer::SetFrame(const CanvasFrame& newFrame)
{
	frame = newFrame;
	Invalidate();
}

/* The four corners in the order they are drawn, starting at the top left. */
void QuickCut::EditorItemsLayer::SetBrush(const CanvasBrush& newBrush)
{
	if (brush.isShown == false && newBrush.isShown == false)
		return;

	brush = newBrush;
	brushPicture = nullptr;
	Invalidate();
}

bool QuickCut::EditorItemsLayer::IsBrushing() const
{
	return isBrushing;
}

LightWinUI3::Point QuickCut::EditorItemsLayer::ToCanvasPart(Point point) const
{
	Rect canvas = GetCanvas();
	return Point((point.x - canvas.x) / canvas.width, (point.y - canvas.y) / canvas.height);
}

/* The painted parts in red and a circle as large as the brush. */
void QuickCut::EditorItemsLayer::PaintBrush(Graphics& graphics)
{
	Rect canvas = GetCanvas();
	int width = (int)std::ceil(canvas.width);
	int height = (int)std::ceil(canvas.height);
	if (brushPicture == nullptr && brush.strokes != nullptr && width > 0 && height > 0)
	{
		std::vector<BYTE> mask((size_t)width * height * 4, 0);
		{
			Gdiplus::Bitmap bitmap(width, height, width * 4, PixelFormat32bppRGB, mask.data());
			Gdiplus::Graphics painter(&bitmap);
			painter.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
			float shownWidth = brush.placement.width * canvas.width;
			float shownHeight = brush.placement.height * canvas.height;
			painter.TranslateTransform(brush.placement.centerX * canvas.width, brush.placement.centerY * canvas.height);
			painter.RotateTransform(brush.placement.rotation);
			painter.TranslateTransform(brush.offsetX * shownWidth, brush.offsetY * shownHeight);
			painter.RotateTransform(brush.rotation);
			PaintBrushStrokes(painter, *brush.strokes, shownWidth, shownHeight);
			painter.Flush();
		}
		brushPicture = std::make_shared<Gdiplus::Bitmap>(width, height, PixelFormat32bppARGB);
		Gdiplus::BitmapData data = {};
		Gdiplus::Rect area(0, 0, width, height);
		if (brushPicture->LockBits(&area, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &data) == Gdiplus::Ok)
		{
			for (int y = 0; y < height; y++)
			{
				BYTE* row = (BYTE*)data.Scan0 + (std::ptrdiff_t)y * data.Stride;
				for (int x = 0; x < width; x++)
				{
					row[x * 4] = 60;
					row[x * 4 + 1] = 40;
					row[x * 4 + 2] = 240;
					row[x * 4 + 3] = (BYTE)(mask[((size_t)y * width + x) * 4] * 120 / 255);
				}
			}
			brushPicture->UnlockBits(&data);
		}
	}
	if (brushPicture != nullptr)
		graphics.DrawImage(brushPicture.get(), Rect(canvas.x, canvas.y, (float)width, (float)height));
	if (isBrushPointShown == false)
		return;

	float radius = std::max(1.5f, brush.size * canvas.height * 0.5f);
	graphics.DrawCircle(Color::FromArgb(150, 0, 0, 0), brushPoint, radius + 1.0f, 1.0f);
	graphics.DrawCircle(Color::FromArgb(255, 255, 255, 255), brushPoint, radius, 1.4f);
}

void QuickCut::EditorItemsLayer::OnMouseLeave()
{
	if (isBrushPointShown)
		Invalidate();
	isBrushPointShown = false;
	Control::OnMouseLeave();
}

std::vector<LightWinUI3::Point> QuickCut::EditorItemsLayer::GetFrameCorners(const CanvasFrame& shown) const
{
	Rect canvas = GetCanvas();
	float angle = shown.rotation * 3.14159265f / 180.0f;
	std::vector<Point> corners;
	for (int i = 0; i < 4; i++)
	{
		float x = (i == 1 || i == 2 ? 0.5f : -0.5f) * shown.width * canvas.width;
		float y = (i >= 2 ? 0.5f : -0.5f) * shown.height * canvas.height;
		corners.push_back(Point(canvas.x + shown.centerX * canvas.width + x * std::cos(angle) - y * std::sin(angle), canvas.y + shown.centerY * canvas.height + x * std::sin(angle) + y * std::cos(angle)));
	}

	return corners;
}

/* Below the frame, or inside of it when there's no room. */
LightWinUI3::Point QuickCut::EditorItemsLayer::GetTurnHandle(const CanvasFrame& shown) const
{
	std::vector<Point> corners = GetFrameCorners(shown);
	Point bottom((corners[2].x + corners[3].x) * 0.5f, (corners[2].y + corners[3].y) * 0.5f);
	Point center((corners[0].x + corners[2].x) * 0.5f, (corners[0].y + corners[2].y) * 0.5f);
	float length = std::max(1.0f, std::hypot(bottom.x - center.x, bottom.y - center.y));
	Point direction((bottom.x - center.x) / length, (bottom.y - center.y) / length);
	Point outside(bottom.x + direction.x * 20.0f, bottom.y + direction.y * 20.0f);
	Rect room = GetLocalBounds().Inflate(-10.0f, -10.0f);
	if (room.Contains(outside))
		return outside;

	Point inside(bottom.x - direction.x * 24.0f, bottom.y - direction.y * 24.0f);
	return Point(std::max(room.x, std::min(room.Right(), inside.x)), std::max(room.y, std::min(room.Bottom(), inside.y)));
}

QuickCut::EditorItemsLayer::FramePart QuickCut::EditorItemsLayer::FramePartAt(Point point) const
{
	if (frame.isShown == false || isInteractive == false)
		return FramePart::None;

	Point turn = GetTurnHandle(frame);
	if (frame.isRotatable && std::hypot(turn.x - point.x, turn.y - point.y) < 11.0f)
		return FramePart::Turn;

	/* Corners outside of the canvas can be taken at its edge. */
	Rect local = GetLocalBounds().Inflate(-5.0f, -5.0f);
	std::vector<Point> corners = GetFrameCorners(frame);
	for (const Point& corner : corners)
	{
		Point closest(std::max(local.x, std::min(local.Right(), corner.x)), std::max(local.y, std::min(local.Bottom(), corner.y)));
		if (std::hypot(closest.x - corner.x, closest.y - corner.y) < 24.0f && std::hypot(closest.x - point.x, closest.y - point.y) < 11.0f)
			return FramePart::Corner;
	}

	/* The point turned back into the frame. */
	Rect canvas = GetCanvas();
	float angle = -frame.rotation * 3.14159265f / 180.0f;
	float x = point.x - canvas.x - frame.centerX * canvas.width;
	float y = point.y - canvas.y - frame.centerY * canvas.height;
	bool isInside = std::fabs(x * std::cos(angle) - y * std::sin(angle)) <= std::fabs(frame.width) * canvas.width * 0.5f && std::fabs(x * std::sin(angle) + y * std::cos(angle)) <= std::fabs(frame.height) * canvas.height * 0.5f;
	return isInside ? FramePart::Body : FramePart::None;
}

void QuickCut::EditorItemsLayer::DragFrame(Point point)
{
	if (isMoved == false)
	{
		if (std::hypot(point.x - dragStart.x, point.y - dragStart.y) < 3.0f)
			return;

		isMoved = true;
		if (onFrameStarted)
			onFrameStarted();
	}

	Rect canvas = GetCanvas();
	Point center(canvas.x + dragFrame.centerX * canvas.width, canvas.y + dragFrame.centerY * canvas.height);
	CanvasFrame changed = dragFrame;
	if (draggedFramePart == FramePart::Body)
	{
		changed.centerX += (point.x - dragStart.x) / canvas.width;
		changed.centerY += (point.y - dragStart.y) / canvas.height;
		if (frame.isClip && std::fabs(changed.centerX - 0.5f) * canvas.width < 6.0f)
			changed.centerX = 0.5f;
		if (frame.isClip && std::fabs(changed.centerY - 0.5f) * canvas.height < 6.0f)
			changed.centerY = 0.5f;
	}
	else if (draggedFramePart == FramePart::Corner)
	{
		float before = std::max(4.0f, std::hypot(dragStart.x - center.x, dragStart.y - center.y));
		float factor = std::max(0.02f, std::hypot(point.x - center.x, point.y - center.y) / before);
		changed.width *= factor;
		changed.height *= factor;
	}
	else
	{
		float before = std::atan2(dragStart.y - center.y, dragStart.x - center.x);
		float now = std::atan2(point.y - center.y, point.x - center.x);
		changed.rotation += (now - before) * 180.0f / 3.14159265f;
		changed.rotation = std::round(changed.rotation * 2.0f) / 2.0f;

		/* The shorter way around, and it holds on to every quarter. */
		changed.rotation += std::round((frame.rotation - changed.rotation) / 360.0f) * 360.0f;
		float quarter = std::round(changed.rotation / 90.0f) * 90.0f;
		if (std::fabs(changed.rotation - quarter) < 2.0f)
			changed.rotation = quarter;
	}

	frame = changed;
	Invalidate();
	if (onFrameChanged)
		onFrameChanged(changed);
}

void QuickCut::EditorItemsLayer::PaintFrameHandles(Graphics& graphics)
{
	std::vector<Point> corners = GetFrameCorners(frame);
	Color white = Color::FromArgb(255, 255, 255, 255);
	Color shade = Color::FromArgb(130, 0, 0, 0);
	Color line = frame.isClip ? white : GetPalette().accentDefault;
	std::vector<Point> outline;
	if (frame.isRound)
	{
		Point center((corners[0].x + corners[2].x) * 0.5f, (corners[0].y + corners[2].y) * 0.5f);
		for (int i = 0; i <= 64; i++)
		{
			float angle = i * 6.2831853f / 64.0f;
			outline.push_back(Point(center.x + (corners[1].x - corners[0].x) * 0.5f * std::cos(angle) + (corners[3].x - corners[0].x) * 0.5f * std::sin(angle), center.y + (corners[1].y - corners[0].y) * 0.5f * std::cos(angle) + (corners[3].y - corners[0].y) * 0.5f * std::sin(angle)));
		}
	}
	else
	{
		outline = corners;
		outline.push_back(corners.front());
	}

	/* A frame as large as the canvas is moved inside a little, otherwise nothing of its line could be seen. */
	Rect local = GetLocalBounds().Inflate(-1.0f, -1.0f);
	for (Point& point : outline)
	{
		if (std::fabs(point.x - local.x) < 2.0f || std::fabs(point.x - local.Right()) < 2.0f)
			point.x = std::max(local.x, std::min(local.Right(), point.x));
		if (std::fabs(point.y - local.y) < 2.0f || std::fabs(point.y - local.Bottom()) < 2.0f)
			point.y = std::max(local.y, std::min(local.Bottom(), point.y));
	}
	graphics.DrawLines(shade, outline, 3.0f);
	graphics.DrawLines(line, outline, 1.5f);
	for (const Point& corner : corners)
	{
		graphics.FillCircle(shade, corner, 6.0f);
		graphics.FillCircle(white, corner, 5.0f);
	}

	if (frame.isRotatable == false)
		return;
	Point turn = GetTurnHandle(frame);
	graphics.FillCircle(shade, turn, 10.0f);
	graphics.FillCircle(white, turn, 9.0f);
	graphics.DrawArc(Color::FromArgb(255, 40, 40, 40), Rect(turn.x - 4.0f, turn.y - 4.0f, 8.0f, 8.0f), -60.0f, 290.0f, 1.4f, true);
}

LightWinUI3::Rect QuickCut::EditorItemsLayer::GetCanvas() const
{
	/* The same fitted rectangle that the player draws its picture in, then zoom and pan. */
	float width = std::max(1.0f, bounds.width);
	float height = std::max(1.0f, bounds.height);
	float canvasAspect = std::max(0.05f, aspect);
	float fitWidth = width;
	float fitHeight = width / canvasAspect;
	if (fitHeight > height)
	{
		fitHeight = height;
		fitWidth = height * canvasAspect;
	}
	fitWidth *= zoom;
	fitHeight *= zoom;
	return Rect((width - fitWidth) * 0.5f + pan.x, (height - fitHeight) * 0.5f + pan.y, fitWidth, fitHeight);
}

const QuickCut::TimelineItem* QuickCut::EditorItemsLayer::FindItem(int id) const
{
	for (const TimelineItem& item : items)
	{
		if (item.id == id && item.IsVisual() && item.IsActiveAt(seconds))
			return &item;
	}

	return nullptr;
}

/* Turns a point back by the rotation of the item, around the middle of the item. */
LightWinUI3::Point QuickCut::EditorItemsLayer::ToItemSpace(const TimelineItem& item, Point point) const
{
	Rect canvas = GetCanvas();
	Point center(canvas.x + (item.centerX + item.shownX) * canvas.width, canvas.y + (item.centerY + item.shownY) * canvas.height);
	float angle = -item.rotation * 3.14159265f / 180.0f;
	float x = point.x - center.x;
	float y = point.y - center.y;
	return Point(center.x + x * std::cos(angle) - y * std::sin(angle), center.y + x * std::sin(angle) + y * std::cos(angle));
}

/* The corner that changes the size. */
LightWinUI3::Point QuickCut::EditorItemsLayer::GetHandle(const TimelineItem& item) const
{
	Rect canvas = GetCanvas();
	Rect frame = GetTimelineItemBounds(item, canvas);
	TimelineItem turned = item;
	turned.rotation = -item.rotation;
	return ToItemSpace(turned, Point(frame.Right(), frame.Bottom()));
}

int QuickCut::EditorItemsLayer::ItemAt(Point point) const
{
	for (size_t i = items.size(); i-- > 0;)
	{
		const TimelineItem& item = items[i];
		if (item.IsVisual() && item.IsActiveAt(seconds) && GetTimelineItemBounds(item, GetCanvas()).Contains(ToItemSpace(item, point)))
			return item.id;
	}

	return -1;
}

void QuickCut::EditorItemsLayer::OnPaint(Graphics& graphics)
{
	/* The texts themselves are in the picture of the player already, in front of or behind the clips. */
	Rect canvas = GetCanvas();
	graphics.PushClip(GetLocalBounds());
	if (isInteractive && brush.isShown)
		PaintBrush(graphics);
	else if (isInteractive && frame.isShown)
		PaintFrameHandles(graphics);

	const TimelineItem* selected = isInteractive ? FindItem(selectedId) : nullptr;
	if (selected != nullptr)
	{
		Rect frame = GetTimelineItemBounds(*selected, canvas);
		TimelineItem turned = *selected;
		turned.rotation = -selected->rotation;
		std::vector<Point> corners;
		for (Point corner : { Point(frame.x, frame.y), Point(frame.Right(), frame.y), Point(frame.Right(), frame.Bottom()), Point(frame.x, frame.Bottom()), Point(frame.x, frame.y) })
			corners.push_back(ToItemSpace(turned, corner));

		graphics.DrawLines(Color::FromArgb(150, 0, 0, 0), corners, 3.0f);
		graphics.DrawLines(GetPalette().accentDefault, corners, 1.5f);
		graphics.FillCircle(Color::FromArgb(255, 255, 255, 255), corners[2], 6.0f);
		graphics.FillCircle(GetPalette().accentDefault, corners[2], 4.0f);
	}
	if (countdown.empty() == false)
	{
		TimelineItem number;
		number.text = countdown;
		number.size = 0.5f;
		number.textSettings.isBold = true;
		number.textSettings.hasStroke = true;
		number.textSettings.strokeWidth = 14.0f;
		PaintTimelineItem(*graphics.Native(), number, canvas);
	}
	graphics.PopClip();
}

void QuickCut::EditorItemsLayer::OnMouseMove(const MouseEventArgs& e)
{
	if (isPicking)
	{
		cursor = CursorType::Cross;
		return;
	}
	if (brush.isShown && isInteractive)
	{
		cursor = CursorType::Cross;
		brushPoint = e.location;
		isBrushPointShown = true;
		if (isBrushing && onBrushed)
			onBrushed(ToCanvasPart(e.location), false);
		Invalidate();
		return;
	}
	if (draggedFramePart != FramePart::None)
	{
		DragFrame(e.location);
		return;
	}

	if (draggedId < 0)
	{
		const TimelineItem* selected = FindItem(selectedId);
		bool isOnHandle = false;
		if (selected != nullptr)
		{
			Point handle = GetHandle(*selected);
			isOnHandle = std::hypot(handle.x - e.location.x, handle.y - e.location.y) < 9.0f;
		}
		cursor = isInteractive == false ? CursorType::Arrow : isOnHandle ? CursorType::SizeNWSE : ItemAt(e.location) >= 0 ? CursorType::SizeAll : CursorType::Arrow;
		if (cursor == CursorType::Arrow)
		{
			FramePart part = FramePartAt(e.location);
			cursor = part == FramePart::Corner ? CursorType::SizeNWSE : part == FramePart::Turn ? CursorType::Hand : part == FramePart::Body ? CursorType::SizeAll : CursorType::Arrow;
		}
		return;
	}

	/* A click that shakes a little doesn't move anything. */
	if (isMoved == false)
	{
		if (std::hypot(e.location.x - dragStart.x, e.location.y - dragStart.y) < 3.0f)
			return;

		isMoved = true;
		if (onChangeStarted)
			onChangeStarted();
	}

	Rect canvas = GetCanvas();
	TimelineItem changed = dragItem;
	if (isResizing)
	{
		Point center(canvas.x + (dragItem.centerX + dragItem.shownX) * canvas.width, canvas.y + (dragItem.centerY + dragItem.shownY) * canvas.height);
		float before = std::max(4.0f, std::hypot(dragStart.x - center.x, dragStart.y - center.y));
		float now = std::hypot(e.location.x - center.x, e.location.y - center.y);
		changed.size = std::max(0.02f, std::min(0.8f, dragItem.size * now / before));
	}
	else
	{
		changed.centerX = std::max(0.0f, std::min(1.0f, dragItem.centerX + (e.location.x - dragStart.x) / canvas.width));
		changed.centerY = std::max(0.0f, std::min(1.0f, dragItem.centerY + (e.location.y - dragStart.y) / canvas.height));

		/* The middle of the picture holds on to it. */
		if (std::fabs(changed.centerX - 0.5f) < 0.012f)
			changed.centerX = 0.5f;
		if (std::fabs(changed.centerY - 0.5f) < 0.018f)
			changed.centerY = 0.5f;
	}

	if (onItemChanged)
		onItemChanged(changed);
}

bool QuickCut::EditorItemsLayer::OnMouseDown(const MouseEventArgs& e)
{
	if (e.button != 1 || isInteractive == false)
		return false;

	/* The margins around a picture that doesn't fill the player belong to the player, not to the canvas. A click there clears the choice. */
	if (GetCanvas().Contains(e.location) == false && FramePartAt(e.location) == FramePart::None)
	{
		if (window != nullptr)
			window->SetFocusControl(nullptr, false);
		if (onItemSelected)
			onItemSelected(-1);
		return true;
	}

	if (window != nullptr)
		window->SetFocusControl(nullptr, false);
	isResizing = false;
	isMoved = false;
	if (isPicking)
	{
		Rect canvas = GetCanvas();
		if (onPicked)
			onPicked(Point((e.location.x - canvas.x) / canvas.width, (e.location.y - canvas.y) / canvas.height));
		return true;
	}

	if (brush.isShown)
	{
		isBrushing = true;
		brushPoint = e.location;
		if (onBrushed)
			onBrushed(ToCanvasPart(e.location), true);
		return true;
	}

	const TimelineItem* selected = FindItem(selectedId);
	if (selected != nullptr)
	{
		Point handle = GetHandle(*selected);
		isResizing = std::hypot(handle.x - e.location.x, handle.y - e.location.y) < 9.0f;
	}

	draggedId = isResizing ? selectedId : ItemAt(e.location);

	/* Texts lie above the clip, but not above the handles of its frame. The clip is asked with a point from 0 to 1. */
	FramePart part = FramePartAt(e.location);
	if (draggedId < 0 && part == FramePart::None && onPictureClicked && onPictureClicked(ToCanvasPart(e.location)))
	{
		part = FramePartAt(e.location);
		if (part == FramePart::None)
			return true;
	}
	if ((draggedId < 0 && part != FramePart::None) || part == FramePart::Corner || part == FramePart::Turn)
	{
		draggedId = -1;
		draggedFramePart = part;
		dragFrame = frame;
		dragStart = e.location;
		return true;
	}
	if ((draggedId != selectedId || draggedId < 0) && onItemSelected)
		onItemSelected(draggedId);

	const TimelineItem* dragged = FindItem(draggedId);
	if (dragged == nullptr)
	{
		draggedId = -1;
		return true;
	}

	dragItem = *dragged;
	dragStart = e.location;
	return true;
}

void QuickCut::EditorItemsLayer::OnMouseUp(const MouseEventArgs&)
{
	isBrushing = false;
	draggedId = -1;
	draggedFramePart = FramePart::None;
}

void QuickCut::EditorItemsLayer::OnCaptureLost()
{
	isBrushing = false;
	draggedId = -1;
	draggedFramePart = FramePart::None;
	Control::OnCaptureLost();
}

void QuickCut::EditorLibraryGrid::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::List;
	element.name = accessibleName.empty() ? Tr(L"Library") : accessibleName;
}

int QuickCut::EditorLibraryGrid::GetAccessiblePartCount() const
{
	return (int)shownTiles.size();
}

void QuickCut::EditorLibraryGrid::DescribePart(int part, AccessibleElement& element) const
{
	const LibraryTile& tile = tiles[(size_t)shownTiles[(size_t)part]];
	element.role = AccessibleRole::ListItem;
	element.name = tile.name;
	element.help = tile.badge;
	if (hasFavorites)
	{
		std::wstring favorite = Tr(tile.isFavorite ? L"Remove from the favorites" : L"Add to the favorites");
		element.help = element.help.empty() ? favorite : element.help + L". " + favorite;
		element.keys = L"F";
	}
	element.canClick = true;
	element.selectState = tile.isChecked || tile.id == activeId ? 1 : 0;
	element.position = part + 1;
	element.count = (int)shownTiles.size();
	element.bounds = GetTileBounds(part);
}

int QuickCut::EditorLibraryGrid::GetActivePart() const
{
	return focusedTile;
}

void QuickCut::EditorLibraryGrid::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	if (part < 0 || part >= (int)shownTiles.size())
		return;
	focusedTile = part;
	ShowRange(GetTileBounds(part).y + scrollY, GetTileBounds(part).Bottom() + scrollY);
	int id = tiles[(size_t)shownTiles[(size_t)part]].id;
	if (action == AccessibleAction::Click && hasAddButton && onTileAdd)
		onTileAdd(id);
	else if (action != AccessibleAction::ScrollTo && onTileClick)
		onTileClick(id);
}

void QuickCut::EditorSliderList::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::List;
	element.name = accessibleName.empty() ? Tr(L"Settings") : accessibleName;
}

int QuickCut::EditorSliderList::GetAccessiblePartCount() const
{
	return (int)rows.size();
}

void QuickCut::EditorSliderList::DescribePart(int part, AccessibleElement& element) const
{
	const SliderRow& row = rows[(size_t)part];
	element.role = AccessibleRole::Slider;
	element.name = row.name;
	element.value = row.format ? row.format(row.value) : std::to_wstring((int)std::lround(row.value));
	element.hasNumber = true;
	element.number = row.value;
	element.minimum = row.minimum;
	element.maximum = row.maximum;
	element.step = (row.maximum - row.minimum) / 100.0;
	element.bounds = GetRowBounds(part);
}

int QuickCut::EditorSliderList::GetActivePart() const
{
	return focusedRow;
}

void QuickCut::EditorSliderList::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	if (part < 0 || part >= (int)rows.size())
		return;
	focusedRow = part;
	ShowRange(part * rowHeight, (part + 1) * rowHeight);
	if (action != AccessibleAction::SetNumber)
		return;
	if (onChangeStarted)
		onChangeStarted();
	ChangeValue(part, (float)number);
}

void QuickCut::EditorSubtitleList::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::List;
	element.name = Tr(L"Subtitles");
}

int QuickCut::EditorSubtitleList::GetAccessiblePartCount() const
{
	return (int)items.size();
}

void QuickCut::EditorSubtitleList::DescribePart(int part, AccessibleElement& element) const
{
	const TimelineItem& item = items[(size_t)part];
	element.role = AccessibleRole::ListItem;
	element.name = item.text;
	std::replace(element.name.begin(), element.name.end(), L'\n', L' ');
	element.help = FormatSeconds(item.startSeconds);
	element.canClick = true;
	element.selectState = item.id == selectedId ? 1 : 0;
	element.position = part + 1;
	element.count = (int)items.size();
	element.bounds = Rect(0.0f, part * rowHeight - scrollY, bounds.width - scrollBarRoom, rowHeight);
}

void QuickCut::EditorSubtitleList::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	if (part < 0 || part >= (int)items.size())
		return;
	if (action == AccessibleAction::ScrollTo)
	{
		if (activePart != part)
			SetActivePart(part);
		ShowRange(part * rowHeight, (part + 1) * rowHeight);
		return;
	}
	ShowRange(part * rowHeight, (part + 1) * rowHeight);
	activePart = part;
	if (onSelected)
		onSelected(items[(size_t)part].id);
}
