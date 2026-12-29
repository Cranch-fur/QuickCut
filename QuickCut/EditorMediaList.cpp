#include "Editor.h"
#include "EditorParts.h"

#include <algorithm>
#include <cwctype>
#include <set>






/* The media tab: the rail on the left and the files. */
namespace QuickCut
{
	using namespace LightWinUI3;
	using namespace EditorParts;

	/* Paints a deterministic audio waveform centered vertically inside the strip. */
	static void PaintWaveformBars(Graphics& graphics, const Rect& strip, int seed, Color barColor, float top, float bottom)
	{
		float centerY = (top + bottom) * 0.5f;
		float maxH = std::max(4.0f, (bottom - top) * 0.92f);
		int count = (int)((strip.width - 12.0f) / 4.0f);
		for (int i = 0; i < count; i++)
		{
			float amplitude = 0.16f + 0.84f * std::fabs(std::sin(i * 0.37f + seed * 1.7f) * std::sin(i * 0.13f + 0.7f + seed * 0.31f));
			if (i % 19 == 3)
				amplitude = 0.95f;

			float barH = std::max(2.0f, amplitude * maxH);
			float x = strip.x + 6.0f + i * 4.0f;
			graphics.FillRoundedRectangle(barColor, Rect(x, centerY - barH * 0.5f, 2.2f, barH), 1.0f);
		}
	}

	/* Paints real waveform peaks (from DecodeAudioWaveform) inside the strip. */
	static void PaintWaveformPeaks(Graphics& graphics, const Rect& strip, const std::vector<float>& peaks, Color barColor, float top, float bottom)
	{
		float centerY = (top + bottom) * 0.5f;
		float maxH = std::max(4.0f, (bottom - top) * 0.92f);
		int count = std::max(1, (int)((strip.width - 12.0f) / 4.0f));
		for (int i = 0; i < count; i++)
		{
			float amplitude = 0.16f + 0.84f * std::fabs(std::sin(i * 0.37f) * std::sin(i * 0.13f + 0.7f));
			if (peaks.empty() == false)
			{
				size_t index = (size_t)((double)i / (double)count * (double)peaks.size());
				index = std::min(index, peaks.size() - 1);
				amplitude = std::max(0.05f, std::min(1.0f, peaks[index]));
			}

			float barH = std::max(2.0f, amplitude * maxH);
			float x = strip.x + 6.0f + i * 4.0f;
			graphics.FillRoundedRectangle(barColor, Rect(x, centerY - barH * 0.5f, 2.2f, barH), 1.0f);
		}
	}




	EditorMediaRail::EditorMediaRail()
	{
		this->focusable = true;
		this->navigatesParts = true;
		this->cursor = CursorType::Hand;
		this->items = { Tr(L"Subprojects"), Tr(L"Yours"), Tr(L"Library") };
	}

	void EditorMediaRail::SetItems(const std::vector<std::wstring>& newItems)
	{
		this->items = newItems;
		this->selectedIndex = std::max(0, std::min((int)this->items.size() - 1, this->selectedIndex));
		this->Invalidate();
	}

	Rect EditorMediaRail::GetRowBounds(int index) const
	{
		return Rect(4.0f, 4.0f + index * this->rowHeight, std::max(0.0f, this->bounds.width - 8.0f), this->rowHeight);
	}

	int EditorMediaRail::RowAt(Point point) const
	{
		if (point.x < 4.0f || point.x >= this->bounds.width - 4.0f || point.y < 4.0f)
			return -1;

		int index = (int)((point.y - 4.0f) / this->rowHeight);
		return index >= 0 && index < (int)this->items.size() ? index : -1;
	}

	int EditorMediaRail::GetSelectedIndex() const
	{
		return this->selectedIndex;
	}

	void EditorMediaRail::SetSelectedIndex(int index, bool notify)
	{
		if (this->items.empty())
			return;

		index = std::max(0, std::min((int)this->items.size() - 1, index));
		if (index == this->selectedIndex)
			return;

		this->selectedIndex = index;
		this->Invalidate();
		if (notify && this->onSelectedIndexChanged)
			this->onSelectedIndexChanged(index);
	}

	void EditorMediaRail::OnPaint(Graphics& graphics)
	{
		const Palette& palette = this->GetPalette();
		bool isEnabled = this->IsEffectivelyEnabled();
		Color surface = this->GetParentSurfaceColor();
		Font font = Typography::GetFont(TextStyle::Caption);

		for (int i = 0; i < (int)this->items.size(); i++)
		{
			Rect row = this->GetRowBounds(i);
			bool isSelected = i == this->selectedIndex;
			bool isHot = i == this->hotIndex;
			bool isPressed = i == this->pressedIndex && isHot;
			Color fill = Rendering::GetItemFill(isSelected, isHot, isPressed, isEnabled);
			graphics.FillRoundedRectangle(fill, row, Rendering::controlCornerRadius);
			if (isSelected)
				Rendering::DrawSelectionIndicator(graphics, row, isEnabled, 1.0f);

			Color background = Rendering::Compose(fill, surface);
			Color color = isEnabled == false ? palette.textDisabled : isSelected ? palette.textPrimary : isHot ? palette.textPrimary : palette.textSecondary;
			TextFormat format;
			format.vertical = VerticalAlignment::Center;
			format.singleLine = true;
			format.ellipsis = true;
			graphics.DrawText(this->items[i], font, Rect(row.x + 14.0f, row.y, std::max(0.0f, row.width - 18.0f), row.height), Rendering::Compose(color, background), background, format);
		}
	}

	void EditorMediaRail::OnMouseMove(const MouseEventArgs& e)
	{
		int index = this->RowAt(e.location);
		if (index != this->hotIndex)
		{
			this->hotIndex = index;
			this->Invalidate();
		}
	}

	void EditorMediaRail::OnMouseLeave()
	{
		this->hotIndex = -1;
		this->pressedIndex = -1;
		this->Invalidate();
	}

	bool EditorMediaRail::OnMouseDown(const MouseEventArgs& e)
	{
		if (e.button != 1 || this->IsEffectivelyEnabled() == false)
			return false;

		int index = this->RowAt(e.location);
		if (index < 0)
			return false;

		this->pressedIndex = index;
		this->hotIndex = index;
		this->Invalidate();
		return true;
	}

	void EditorMediaRail::OnMouseUp(const MouseEventArgs& e)
	{
		int index = this->pressedIndex;
		this->pressedIndex = -1;
		if (index >= 0 && index == this->RowAt(e.location))
			this->SetSelectedIndex(index, true);

		this->Invalidate();
	}




	EditorMediaList::EditorMediaList()
	{
		this->focusable = true;
		this->navigatesParts = true;
		this->cursor = CursorType::Hand;
		this->scrollBar = this->Add(std::make_unique<ScrollBar>());
		this->scrollBar->focusable = false;
		this->scrollBar->visible = false;
		this->scrollBar->onValueChanged = [this]()
		{
			this->scrollY = (float)this->scrollBar->GetValue();
			this->hotRow = -1;
			this->Invalidate();
		};
	}

	/* The width of a tile and with it the height of its 16:9 picture follow the width of the list. */
	void EditorMediaList::UpdateTiles()
	{
		const float minimumTileWidth = 116.0f;
		float room = std::max(40.0f, this->bounds.width - 14.0f); // The scroll bar has the rest.
		bool hasMeta = std::any_of(this->items.begin(), this->items.end(), [](const EditorMediaItem& item) { return item.asset != nullptr; });

		if (this->isList)
		{
			this->columnCount = 1;
			this->tileWidth = room;
			this->tileHeight = 74.0f;
			this->contentHeight = this->visibleItems.size() * this->tileHeight + 4.0f;
			return;
		}
		this->columnCount = std::max(1, (int)(room / minimumTileWidth));
		this->tileWidth = std::floor(room / (float)this->columnCount);
		this->tileHeight = std::round((this->tileWidth - 12.0f) * 9.0f / 16.0f) + 34.0f + (hasMeta ? 16.0f : 0.0f);

		int rows = ((int)this->visibleItems.size() + this->columnCount - 1) / this->columnCount;
		this->contentHeight = rows * this->tileHeight + 4.0f;
	}

	void EditorMediaList::UpdateScrollBar()
	{
		float maximum = this->GetMaximumScroll();
		this->scrollBar->visible = maximum > 0.0f;
		if (maximum <= 0.0f)
			return;

		std::function<void()> handler = std::move(this->scrollBar->onValueChanged);
		this->scrollBar->onValueChanged = nullptr;
		this->scrollBar->SetBounds(this->bounds.width - 16.0f, 0.0f, 16.0f, this->bounds.height);
		this->scrollBar->SetState(0, (int)std::ceil(this->contentHeight), (int)this->bounds.height, (int)std::lround(this->scrollY));
		this->scrollBar->onValueChanged = std::move(handler);
	}

	void EditorMediaList::RebuildVisible()
	{
		this->visibleItems.clear();
		for (int i = 0; i < (int)this->items.size(); i++)
		{
			if (this->Matches(this->items[i]))
				this->visibleItems.push_back(i);
		}
		auto isBefore = [this](int a, int b)
		{
			const EditorMediaItem& first = this->items[(size_t)a];
			const EditorMediaItem& second = this->items[(size_t)b];
			switch (this->sort)
			{
				case MediaSort::Name: return CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, first.name.c_str(), -1, second.name.c_str(), -1) == CSTR_LESS_THAN;
				case MediaSort::Kind: return first.kind < second.kind;
				case MediaSort::Length: return (first.asset != nullptr ? first.asset->info.durationSeconds : 0.0) < (second.asset != nullptr ? second.asset->info.durationSeconds : 0.0);
				default: return a < b;
			}
		};
		std::stable_sort(this->visibleItems.begin(), this->visibleItems.end(), [this, isBefore](int a, int b) { return this->isDescending ? isBefore(b, a) : isBefore(a, b); });

		this->UpdateTiles();
		this->hotRow = -1;
		this->pressedRow = -1;
		if (this->selectedItem >= 0 && this->RowOfItem(this->selectedItem) < 0)
		{
			this->selectedItem = this->visibleItems.empty() ? -1 : this->visibleItems.front();
			if (this->selectedItem >= 0 && this->onSelectionChanged)
				this->onSelectionChanged(this->selectedItem);
		}

		this->ClampScroll();
	}

	bool EditorMediaList::Matches(const EditorMediaItem& item) const
	{
		if (this->filterKind >= 0 && item.kind != this->filterKind)
			return false;

		if (this->searchText.empty())
			return true;

		std::wstring name = item.name;
		std::wstring query = this->searchText;
		for (wchar_t& character : name)
			character = (wchar_t)std::towlower(character);
		for (wchar_t& character : query)
			character = (wchar_t)std::towlower(character);

		return name.find(query) != std::wstring::npos;
	}

	Rect EditorMediaList::GetRowBounds(int row) const
	{
		return Rect((row % this->columnCount) * this->tileWidth, (row / this->columnCount) * this->tileHeight - this->scrollY, this->tileWidth, this->tileHeight);
	}

	int EditorMediaList::RowAt(Point point) const
	{
		for (int row = 0; row < (int)this->visibleItems.size(); row++)
		{
			if (this->GetRowBounds(row).Contains(point))
				return row;
		}

		return -1;
	}

	int EditorMediaList::RowOfItem(int itemIndex) const
	{
		for (int row = 0; row < (int)this->visibleItems.size(); row++)
		{
			if (this->visibleItems[row] == itemIndex)
				return row;
		}

		return -1;
	}

	float EditorMediaList::GetMaximumScroll() const
	{
		return std::max(0.0f, this->contentHeight - this->bounds.height);
	}

	void EditorMediaList::ClampScroll()
	{
		this->scrollY = std::max(0.0f, std::min(this->GetMaximumScroll(), this->scrollY));
		this->UpdateScrollBar();
	}

	void EditorMediaList::EnsureSelectionVisible()
	{
		int row = this->RowOfItem(this->selectedItem);
		if (row < 0)
			return;

		float top = (row / this->columnCount) * this->tileHeight;
		float bottom = top + this->tileHeight;
		if (top < this->scrollY)
			this->scrollY = top;
		else if (bottom > this->scrollY + this->bounds.height)
			this->scrollY = bottom - this->bounds.height;

		this->ClampScroll();
	}

	void EditorMediaList::SetItems(const std::vector<EditorMediaItem>& newItems)
	{
		this->items = newItems;
		this->selectedItem = -1;
		this->scrollY = 0.0f;
		this->RebuildVisible();
		this->Invalidate();
	}

	void EditorMediaList::AddItem(const EditorMediaItem& item)
	{
		this->items.push_back(item);
		this->selectedItem = (int)this->items.size() - 1;
		this->RebuildVisible();
		this->EnsureSelectionVisible();
		if (this->onSelectionChanged && this->selectedItem >= 0)
			this->onSelectionChanged(this->selectedItem);
		this->Invalidate();
	}

	int EditorMediaList::GetItemCount() const
	{
		return (int)this->items.size();
	}

	int EditorMediaList::GetSelectedItem() const
	{
		return this->selectedItem;
	}

	const EditorMediaItem* EditorMediaList::GetItem(int index) const
	{
		if (index < 0 || index >= (int)this->items.size())
			return nullptr;
		return &this->items[index];
	}

	const EditorMediaItem* EditorMediaList::GetSelectedMedia() const
	{
		return this->GetItem(this->selectedItem);
	}

	void EditorMediaList::SetFilter(int kind)
	{
		this->filterKind = kind;
		this->scrollY = 0.0f;
		this->RebuildVisible();
		this->EnsureSelectionVisible();
		this->Invalidate();
	}

	void EditorMediaList::SetList(bool isOn)
	{
		this->isList = isOn;
		this->RebuildVisible();
		this->EnsureSelectionVisible();
		this->Invalidate();
	}

	bool EditorMediaList::IsList() const
	{
		return this->isList;
	}

	void EditorMediaList::SetSort(MediaSort newSort, bool isNewDescending)
	{
		this->sort = newSort;
		this->isDescending = isNewDescending;
		this->RebuildVisible();
		this->EnsureSelectionVisible();
		this->Invalidate();
	}

	MediaSort EditorMediaList::GetSort() const
	{
		return this->sort;
	}

	bool EditorMediaList::IsDescending() const
	{
		return this->isDescending;
	}

	void EditorMediaList::SetUsed(const std::set<std::wstring>& paths)
	{
		if (paths == this->usedPaths)
			return;

		this->usedPaths = paths;
		this->Invalidate();
	}

	void EditorMediaList::PaintUsedMark(Graphics& graphics, const Rect& strip)
	{
		std::wstring text = Tr(L"Added");
		Font font(8.5f, false);
		float width = std::ceil(Graphics::MeasureText(text, font).width) + 10.0f;
		Rect mark(strip.x + 4.0f, strip.y + 4.0f, width, 16.0f);
		TextFormat format;
		format.horizontal = TextHorizontalAlignment::Center;
		graphics.FillRoundedRectangle(Color::FromArgb(185, 16, 18, 22), mark, 3.0f);
		graphics.DrawText(text, font, mark, Color::FromArgb(255, 255, 255, 255), format);
	}

	/* The whole file in one row: the pictures of a video beside each other, or the waves of a sound. */
	void EditorMediaList::PaintRow(Graphics& graphics, int row, const EditorMediaItem& item, const Rect& bounds, Color surface)
	{
		const Palette& palette = this->GetPalette();
		bool isSelected = this->visibleItems[(size_t)row] == this->selectedItem;
		Color fill = isSelected || row == this->hotRow ? palette.subtleFillSecondary : Color::Transparent();
		graphics.FillRoundedRectangle(fill, bounds.Inflate(-1.0f, -1.0f), 5.0f);
		Color rowSurface = Rendering::Compose(fill, surface);
		Rect strip(bounds.x + 6.0f, bounds.y + 5.0f, std::max(20.0f, bounds.width - 12.0f), 46.0f);
		Gdiplus::GraphicsPath path;
		Rendering::CreateRoundedRectanglePath(strip, 4.0f, path);
		graphics.PushClip(path);
		std::shared_ptr<Gdiplus::Bitmap> thumbnail = item.asset != nullptr ? item.asset->thumbnail : nullptr;
		if (thumbnail != nullptr && thumbnail->GetHeight() > 0)
		{
			graphics.FillRectangle(Color::FromArgb(255, 0, 0, 0), strip);
			std::shared_ptr<MediaFilmstrip> film = item.asset->filmstrip;
			bool hasFilm = film != nullptr && film->isReady && film->frames.empty() == false;
			float width = std::max(20.0f, strip.height * thumbnail->GetWidth() / thumbnail->GetHeight());
			int count = (int)std::ceil(strip.width / width);
			for (int i = 0; i < count; i++)
			{
				Gdiplus::Bitmap* picture = thumbnail.get();
				if (hasFilm)
					picture = film->frames[std::min(film->frames.size() - 1, (size_t)((i + 0.5f) / count * film->frames.size()))].get();
				graphics.DrawImage(picture, Rect(strip.x + i * width, strip.y, width + 1.0f, strip.height));
			}
		}
		else if (item.kind == 1)
		{
			graphics.FillRectangle(Color::FromArgb(255, 16, 46, 88), strip);
			static const std::vector<float> none;
			const std::vector<float>& peaks = item.asset != nullptr ? item.asset->waveform : none;
			for (float x = 2.0f; x < strip.width - 2.0f && peaks.empty() == false; x += 3.0f)
			{
				float height = std::max(1.0f, peaks[std::min(peaks.size() - 1, (size_t)(x / strip.width * peaks.size()))] * (strip.height - 8.0f));
				graphics.FillRectangle(Color::FromArgb(255, 36, 140, 206), Rect(strip.x + x, strip.Bottom() - 2.0f - height, 2.0f, height));
			}
		}
		else
			PaintMiniScene(graphics, strip, item.seed, 0, 0.0f);
		graphics.PopClip();
		if (isSelected)
			graphics.DrawRoundedRectangle(palette.accentDefault, strip, 4.0f, 1.5f);
		if (item.duration.empty() == false)
			this->PaintDuration(graphics, strip, item.duration);
		if (item.asset != nullptr && this->usedPaths.find(item.asset->info.path) != this->usedPaths.end())
			this->PaintUsedMark(graphics, strip);
		graphics.DrawText(item.name, Typography::GetFont(TextStyle::Caption), Rect(strip.x + 2.0f, strip.Bottom() + 1.0f, std::max(0.0f, strip.width - 4.0f), 18.0f), Rendering::Compose(isSelected ? palette.textPrimary : palette.textSecondary, rowSurface), rowSurface);
	}

	int EditorMediaList::GetFilter() const
	{
		return this->filterKind;
	}

	void EditorMediaList::SetSearch(const std::wstring& text)
	{
		if (this->searchText == text)
			return;

		this->searchText = text;
		this->scrollY = 0.0f;
		this->RebuildVisible();
		this->EnsureSelectionVisible();
		this->Invalidate();
	}

	const std::vector<EditorMediaItem>& EditorMediaList::GetItems() const
	{
		return this->items;
	}

	std::wstring EditorMediaList::GetSelectedName() const
	{
		if (this->selectedItem < 0 || this->selectedItem >= (int)this->items.size())
			return L"";

		return this->items[this->selectedItem].name;
	}

	/* Removes the selected media item, keeps the neighbour selected and scrolls it into view. */
	void EditorMediaList::RemoveSelected()
	{
		if (this->selectedItem < 0 || this->selectedItem >= (int)this->items.size())
			return;

		this->items.erase(this->items.begin() + this->selectedItem);
		if (this->items.empty())
			this->selectedItem = -1;
		else if (this->selectedItem >= (int)this->items.size())
			this->selectedItem = (int)this->items.size() - 1;

		this->RebuildVisible();
		this->EnsureSelectionVisible();
		if (this->onSelectionChanged && this->selectedItem >= 0)
			this->onSelectionChanged(this->selectedItem);
		this->Invalidate();
	}

	/* The whole picture, on black where its proportions differ from those of the tile. */
	void EditorMediaList::PaintAssetStrip(Graphics& graphics, const Rect& strip, const std::shared_ptr<Gdiplus::Bitmap>& bitmap)
	{
		if (bitmap == nullptr || strip.width <= 1.0f || strip.height <= 1.0f || bitmap->GetWidth() == 0 || bitmap->GetHeight() == 0)
			return;

		Gdiplus::GraphicsPath path;
		Rendering::CreateRoundedRectanglePath(strip, 6.0f, path);
		graphics.PushClip(path);
		graphics.DrawImage(bitmap.get(), Rendering::GetZoomRectangle((float)bitmap->GetWidth(), (float)bitmap->GetHeight(), strip));
		graphics.PopClip();
	}

	void EditorMediaList::PaintWaveform(Graphics& graphics, const Rect& strip, int seed, Color surface, const std::vector<float>* peaks)
	{
		const Palette& palette = this->GetPalette();
		Gdiplus::GraphicsPath path;
		Rendering::CreateRoundedRectanglePath(strip, 6.0f, path);
		graphics.PushClip(path);

		Color base = Rendering::Compose(palette.accentDefault.WithAlpha(0x3D), surface);
		graphics.FillRectangle(base, strip);
		Color barColor = Rendering::Compose(palette.accentTextPrimary, base);
		if (peaks != nullptr && peaks->empty() == false)
			PaintWaveformPeaks(graphics, strip, *peaks, barColor, strip.y + 4.0f, strip.Bottom() - 4.0f);
		else
			PaintWaveformBars(graphics, strip, seed, barColor, strip.y + 4.0f, strip.Bottom() - 4.0f);

		graphics.PopClip();
	}

	void EditorMediaList::PaintDuration(Graphics& graphics, const Rect& strip, const std::wstring& duration)
	{
		Font font = Typography::GetFont(TextStyle::Caption);
		Size textSize = Graphics::MeasureText(duration, font);
		float width = textSize.width + 10.0f;
		Rect badge(strip.Right() - width - 5.0f, strip.y + 4.0f, width, 16.0f);
		graphics.FillRoundedRectangle(Color::FromArgb(0xA6000000), badge, 3.0f);
		TextFormat format;
		format.horizontal = TextHorizontalAlignment::Center;
		format.vertical = VerticalAlignment::Center;
		graphics.DrawText(duration, font, badge, Color::FromArgb(255, 255, 255, 255), format);
	}

	void EditorMediaList::PaintItem(Graphics& graphics, int row, const EditorMediaItem& item, const Rect& bounds, Color surface)
	{
		const Palette& palette = this->GetPalette();
		bool isEnabled = this->IsEffectivelyEnabled();
		bool isSelected = this->visibleItems[row] == this->selectedItem;
		bool isHot = row == this->hotRow;
		bool isPressed = row == this->pressedRow && isHot;

		Color fill = Color::Transparent();
		if (isSelected)
			fill = palette.subtleFillSecondary;
		else if (isHot)
			fill = isPressed ? palette.subtleFillTertiary : palette.subtleFillSecondary;

		Rect rowRect = bounds.Inflate(-1.0f, -1.0f);
		graphics.FillRoundedRectangle(fill, rowRect, 5.0f);
		Color rowSurface = Rendering::Compose(fill, surface);

		Rect strip(bounds.x + 6.0f, bounds.y + 6.0f, std::max(20.0f, bounds.width - 12.0f), std::round((bounds.width - 12.0f) * 9.0f / 16.0f));
		if (item.asset != nullptr && item.asset->thumbnail != nullptr)
		{
			if (item.asset->info.hasAlpha)
			{
				/* Checkerboard under transparent thumbnails shows the decoded alpha channel. */
				Gdiplus::GraphicsPath checkerPath;
				Rendering::CreateRoundedRectanglePath(strip, 6.0f, checkerPath);
				graphics.PushClip(checkerPath);
				const float cell = 7.0f;
				int columns = (int)std::ceil(strip.width / cell);
				int rows = (int)std::ceil(strip.height / cell);
				for (int cellRow = 0; cellRow < rows; cellRow++)
				{
					for (int cellColumn = 0; cellColumn < columns; cellColumn++)
					{
						Color cellColor = (cellRow + cellColumn) % 2 == 0 ? Color::FromArgb(255, 104, 104, 104) : Color::FromArgb(255, 78, 78, 78);
						graphics.FillRectangle(cellColor, Rect(strip.x + cellColumn * cell, strip.y + cellRow * cell, cell, cell));
					}
				}
				graphics.PopClip();
			}
			else
				graphics.FillRoundedRectangle(Color::FromArgb(255, 0, 0, 0), strip, 6.0f);

			this->PaintAssetStrip(graphics, strip, item.asset->thumbnail);
		}
		else if (item.kind == 1)
			this->PaintWaveform(graphics, strip, item.seed, rowSurface, item.asset != nullptr ? &item.asset->waveform : nullptr);
		else
			PaintMiniScene(graphics, strip, item.seed, 0, 6.0f);

		Color border = isSelected ? palette.accentDefault : Rendering::Compose(palette.dividerStroke, rowSurface);
		graphics.DrawRoundedRectangle(border, strip, 6.0f, isSelected ? 1.5f : 1.0f);
		if (item.duration.empty() == false)
			this->PaintDuration(graphics, strip, item.duration);
		if (item.asset != nullptr && this->usedPaths.find(item.asset->info.path) != this->usedPaths.end())
			this->PaintUsedMark(graphics, strip);

		TextFormat format;
		format.vertical = VerticalAlignment::Center;
		format.singleLine = true;
		format.ellipsis = true;
		Color nameColor = isEnabled == false ? palette.textDisabled : isSelected ? palette.textPrimary : palette.textSecondary;
		graphics.DrawText(item.name, Typography::GetFont(TextStyle::Caption), Rect(strip.x + 2.0f, strip.Bottom() + 4.0f, std::max(0.0f, strip.width - 4.0f), 18.0f), Rendering::Compose(nameColor, rowSurface), rowSurface, format);

		if (item.asset != nullptr)
		{
			Color metaColor = isEnabled == false ? palette.textDisabled : isSelected ? palette.accentTextPrimary : palette.textTertiary;
			Font metaFont(8.5f, false);
			graphics.DrawText(GetMediaSummaryLine(item.asset->info), metaFont, Rect(strip.x + 2.0f, strip.Bottom() + 21.0f, std::max(0.0f, strip.width - 4.0f), 16.0f), Rendering::Compose(metaColor, rowSurface), rowSurface, format);
		}
	}

	void EditorMediaList::OnPaint(Graphics& graphics)
	{
		const Palette& palette = this->GetPalette();
		Color surface = this->GetParentSurfaceColor();

		if (this->visibleItems.empty())
		{
			TextFormat format;
			format.horizontal = TextHorizontalAlignment::Center;
			format.vertical = VerticalAlignment::Center;
			if (this->items.empty())
			{
				/* An empty project begins here. */
				Rect area(6.0f, 4.0f, std::max(20.0f, this->bounds.width - 21.0f), std::max(20.0f, std::min(170.0f, this->bounds.height - 12.0f)));
				Color fill = Rendering::Compose(this->isHovered ? palette.controlFillSecondary : palette.controlFillDefault, surface);
				graphics.FillRoundedRectangle(fill, area, 6.0f);
				graphics.DrawRoundedRectangle(Rendering::Compose(palette.controlStrokeDefault, surface), area, 6.0f, 1.0f);
				PaintEditorGlyph(graphics, EditorGlyph::Import, Point(area.x + area.width * 0.5f, area.y + area.height * 0.5f - 22.0f), 22.0f, Rendering::Compose(palette.accentTextPrimary, fill), 1.5f);
				format.singleLine = false;
				graphics.DrawText(Tr(L"Click here or drop your videos, sounds and pictures"), Typography::GetFont(TextStyle::Caption), Rect(area.x + 12.0f, area.y + area.height * 0.5f, area.width - 24.0f, 36.0f), Rendering::Compose(palette.textSecondary, fill), fill, format);
				return;
			}
			graphics.DrawText(Tr(L"Nothing found"), Typography::GetFont(TextStyle::Caption), Rect(0.0f, 24.0f, this->bounds.width, 24.0f), Rendering::Compose(palette.textSecondary, surface), surface, format);
			return;
		}

		graphics.PushClip(Rect(0.0f, 0.0f, this->bounds.width, this->bounds.height));
		for (int row = 0; row < (int)this->visibleItems.size(); row++)
		{
			Rect rowRect = this->GetRowBounds(row);
			if (rowRect.Bottom() < 0.0f)
				continue;
			if (rowRect.y > this->bounds.height)
				break;

			if (this->isList)
				this->PaintRow(graphics, row, this->items[this->visibleItems[row]], rowRect, surface);
			else
				this->PaintItem(graphics, row, this->items[this->visibleItems[row]], rowRect, surface);
		}
		graphics.PopClip();
	}

	void EditorMediaList::OnBoundsChanged()
	{
		this->UpdateTiles();
		this->ClampScroll();
		this->EnsureSelectionVisible();
	}

	void EditorMediaList::OnMouseMove(const MouseEventArgs& e)
	{
		/* A tile that's pulled away is dragged to the timeline. */
		if (this->pressedRow >= 0 && (this->isDragging || std::hypot(e.location.x - this->pressPoint.x, e.location.y - this->pressPoint.y) > 6.0f))
		{
			this->isDragging = true;
			if (this->onDragged)
				this->onDragged(this->visibleItems[this->pressedRow], this->LocalToWindow(e.location), false);
			return;
		}

		int row = this->RowAt(e.location);
		if (row != this->hotRow)
		{
			this->hotRow = row;
			const EditorMediaItem* item = row >= 0 && row < (int)this->visibleItems.size() ? &this->items[this->visibleItems[row]] : nullptr;
			this->toolTipTitle = item != nullptr ? item->name : L""; // The tile often has no room for all of it.
			this->toolTipText = item != nullptr && item->asset != nullptr ? GetMediaDetailsText(item->asset->info) : L"";
			this->Invalidate();
		}
	}

	void EditorMediaList::OnMouseLeave()
	{
		this->hotRow = -1;
		this->toolTipTitle.clear();
		this->toolTipText.clear();
		this->Invalidate();
	}

	bool EditorMediaList::OnMouseDown(const MouseEventArgs& e)
	{
		if (e.button != 1 || this->IsEffectivelyEnabled() == false)
			return false;

		int row = this->RowAt(e.location);
		if (this->items.empty())
			return true;
		if (row < 0)
			return false;

		this->pressedRow = row;
		this->pressPoint = e.location;
		this->isDragging = false;
		this->hotRow = row;
		this->Invalidate();
		return true;
	}

	void EditorMediaList::OnMouseUp(const MouseEventArgs& e)
	{
		int row = this->pressedRow;
		this->pressedRow = -1;
		if (this->items.empty())
		{
			if (this->onImport && this->GetLocalBounds().Contains(e.location))
				this->onImport();
			return;
		}
		if (this->isDragging)
		{
			this->isDragging = false;
			if (this->onDragged && row >= 0)
				this->onDragged(this->visibleItems[row], this->LocalToWindow(e.location), true);
			this->Invalidate();
			return;
		}

		if (row >= 0 && row == this->RowAt(e.location))
		{
			int itemIndex = this->visibleItems[row];
			if (this->selectedItem != itemIndex)
			{
				this->selectedItem = itemIndex;
				if (this->onSelectionChanged)
					this->onSelectionChanged(this->selectedItem);
			}
		}

		this->Invalidate();
	}

	void EditorMediaList::OnDoubleClick(const MouseEventArgs& e)
	{
		int row = this->RowAt(e.location);
		if (row < 0)
			return;

		this->selectedItem = this->visibleItems[row];
		if (this->onSelectionChanged)
			this->onSelectionChanged(this->selectedItem);
		if (this->onActivate)
			this->onActivate(this->selectedItem);
		this->Invalidate();
	}

	bool EditorMediaList::OnMouseWheel(const MouseEventArgs& e)
	{
		float maximum = this->GetMaximumScroll();
		if (maximum <= 0.0f)
			return false;

		float step = e.wheelDelta > 0 ? -56.0f : 56.0f;
		float next = std::max(0.0f, std::min(maximum, this->scrollY + step));
		if (next != this->scrollY)
		{
			this->scrollY = next;
			this->hotRow = -1;
			this->UpdateScrollBar();
			this->Invalidate();
		}

		return true;
	}
}

void QuickCut::EditorMediaRail::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::List;
	element.name = accessibleName.empty() ? Tr(L"Categories") : accessibleName;
}

int QuickCut::EditorMediaRail::GetAccessiblePartCount() const
{
	return (int)items.size();
}

void QuickCut::EditorMediaRail::DescribePart(int part, AccessibleElement& element) const
{
	element.role = AccessibleRole::ListItem;
	element.name = items[(size_t)part];
	element.selectState = part == selectedIndex ? 1 : 0;
	element.position = part + 1;
	element.count = (int)items.size();
	element.bounds = GetRowBounds(part);
}

void QuickCut::EditorMediaRail::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	if (part < 0 || part >= (int)items.size())
		return;
	if (action == AccessibleAction::ScrollTo)
	{
		if (activePart != part)
			SetActivePart(part);
		return;
	}
	activePart = part;
	SetSelectedIndex(part);
}

void QuickCut::EditorMediaRail::OnActivePartChanged()
{
	if (activePart >= 0)
		SetSelectedIndex(activePart);
}

void QuickCut::EditorMediaList::Describe(AccessibleElement& element) const
{
	element.role = AccessibleRole::List;
	element.name = Tr(L"Media");
}

int QuickCut::EditorMediaList::GetAccessiblePartCount() const
{
	return (int)visibleItems.size();
}

void QuickCut::EditorMediaList::DescribePart(int part, AccessibleElement& element) const
{
	const EditorMediaItem& item = items[(size_t)visibleItems[(size_t)part]];
	element.role = AccessibleRole::ListItem;
	element.name = item.name + (item.duration.empty() ? L"" : L", " + item.duration);
	element.help = item.asset != nullptr ? GetMediaDetailsText(item.asset->info) : L"";
	element.canClick = true;
	element.selectState = visibleItems[(size_t)part] == selectedItem ? 1 : 0;
	element.position = part + 1;
	element.count = (int)visibleItems.size();
	element.bounds = GetRowBounds(part);
}

/* The arrow keys choose a file, Enter puts it on the timeline like a double click. */
void QuickCut::EditorMediaList::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	if (part < 0 || part >= (int)visibleItems.size())
		return;
	if (action == AccessibleAction::ScrollTo)
	{
		if (activePart != part)
			SetActivePart(part);
		return;
	}
	int item = visibleItems[(size_t)part];
	activePart = part;
	if (item != selectedItem)
	{
		selectedItem = item;
		if (onSelectionChanged)
			onSelectionChanged(item);
	}
	EnsureSelectionVisible();
	Invalidate();
	if (action == AccessibleAction::Click && onActivate)
		onActivate(item);
}

void QuickCut::EditorMediaList::OnActivePartChanged()
{
	if (activePart >= 0)
		UseAccessible(activePart, AccessibleAction::Select, L"", 0.0);
}
