#include "Editor.h"
#include "EditorParts.h"

#include <algorithm>






/* The small windows below the player and the one for the acceleration. */
namespace QuickCut
{
	using namespace LightWinUI3;
	using namespace EditorParts;

	static const wchar_t* const kQualityTitles[4] = { L"Full quality", L"High quality", L"Medium quality", L"Low quality" };
	static const wchar_t* const kQualityDescriptions[4] =
	{
		L"The resolution of the original video",
		L"Smooth playback, the exported video keeps its quality",
		L"Smoother playback, the exported video keeps its quality",
		L"The smoothest playback, the exported video keeps its quality",
	};




	EditorZoomPopup::EditorZoomPopup(float initialValue, float minimumValue, float maximumValue) : value(initialValue), minimum(minimumValue), maximum(maximumValue)
	{
		navigatesParts = true;
		this->shadowMargin = 10.0f;
		this->padding = 0.0f;
		this->cornerRadius = 10.0f;
		this->bounds.width = 196.0f + this->shadowMargin * 2.0f;
		this->bounds.height = 40.0f + this->shadowMargin * 2.0f;
		this->surfaceColor = this->GetPalette().flyoutBackground;
	}

	Rect EditorZoomPopup::GetMinusBounds() const
	{
		Rect content = this->GetContentBounds();
		return Rect(content.x + 4.0f, content.y + 6.0f, 28.0f, 28.0f);
	}

	Rect EditorZoomPopup::GetPlusBounds() const
	{
		Rect content = this->GetContentBounds();
		return Rect(content.Right() - 32.0f, content.y + 6.0f, 28.0f, 28.0f);
	}

	Rect EditorZoomPopup::GetSliderBounds() const
	{
		Rect content = this->GetContentBounds();
		return Rect(content.x + 38.0f, content.y + 6.0f, std::max(20.0f, content.width - 76.0f), 28.0f);
	}

	float EditorZoomPopup::GetTrackLeft() const
	{
		return this->GetSliderBounds().x + 8.0f;
	}

	float EditorZoomPopup::GetTrackRight() const
	{
		return this->GetSliderBounds().Right() - 8.0f;
	}

	float EditorZoomPopup::ValueFromX(float x) const
	{
		float left = this->GetTrackLeft();
		float right = this->GetTrackRight();
		float t = (x - left) / std::max(1.0f, right - left);
		t = std::max(0.0f, std::min(1.0f, t));
		return this->minimum + t * (this->maximum - this->minimum);
	}

	float EditorZoomPopup::GetKnobX() const
	{
		float left = this->GetTrackLeft();
		float right = this->GetTrackRight();
		float t = (this->value - this->minimum) / std::max(0.001f, this->maximum - this->minimum);
		return left + (right - left) * std::max(0.0f, std::min(1.0f, t));
	}

	void EditorZoomPopup::NotifyValue()
	{
		if (this->onZoomChanged)
			this->onZoomChanged(this->value);
	}

	void EditorZoomPopup::SetValueFromX(float x)
	{
		float next = this->ValueFromX(x);
		if (std::fabs(next - this->value) < 0.0005f)
			return;
		this->value = next;
		this->NotifyValue();
		this->Invalidate();
	}

	void EditorZoomPopup::ShowAt(Window* window, Point contentWindowPoint)
	{
		if (window == nullptr)
			return;

		this->bounds.x = contentWindowPoint.x - this->shadowMargin;
		this->bounds.y = contentWindowPoint.y - this->shadowMargin;
		window->OpenPopup(std::unique_ptr<Control>(this), Point(this->bounds.x, this->bounds.y));
	}

	void EditorZoomPopup::OnPaint(Graphics& graphics)
	{
		Popup::OnPaint(graphics);
		const Palette& palette = this->GetPalette();
		Color base = this->GetBackgroundColor();
		Rect minus = this->GetMinusBounds();
		Rect plus = this->GetPlusBounds();
		Rect slider = this->GetSliderBounds();

		auto paintButton = [&](const Rect& rect, int part, bool isMinus)
		{
			bool hot = this->hotPart == part;
			bool pressed = hot && this->pressedPart == part;
			if (hot)
				graphics.FillRoundedRectangle(pressed ? palette.subtleFillTertiary : palette.subtleFillSecondary, rect, 6.0f);
			Color icon = Rendering::Compose(hot ? palette.textPrimary : palette.textSecondary, base);
			Point center(rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f);
			graphics.DrawCircle(icon, center, 8.0f, 1.6f);
			graphics.DrawLine(icon, Point(center.x - 4.0f, center.y), Point(center.x + 4.0f, center.y), 1.6f, true);
			if (isMinus == false)
				graphics.DrawLine(icon, Point(center.x, center.y - 4.0f), Point(center.x, center.y + 4.0f), 1.6f, true);
		};

		paintButton(minus, 1, true);
		paintButton(plus, 3, false);

		float lineY = slider.y + slider.height * 0.5f;
		float left = this->GetTrackLeft();
		float right = this->GetTrackRight();
		graphics.FillRoundedRectangle(Rendering::Compose(palette.controlStrongFillDefault.WithAlpha(0x66), base), Rect(left, lineY - 2.0f, right - left, 4.0f), 2.0f);
		float knobX = this->GetKnobX();
		graphics.FillRoundedRectangle(Rendering::Compose(palette.accentDefault, base), Rect(left, lineY - 2.0f, std::max(0.0f, knobX - left), 4.0f), 2.0f);
		graphics.FillRoundedRectangle(Rendering::Compose(palette.textPrimary, base), Rect(knobX - 4.5f, lineY - 9.0f, 9.0f, 18.0f), 3.0f);
	}

	void EditorZoomPopup::OnMouseMove(const MouseEventArgs& e)
	{
		if (this->isDragging)
		{
			this->SetValueFromX(e.location.x);
			return;
		}

		int part = 0;
		if (this->GetMinusBounds().Contains(e.location))
			part = 1;
		else if (this->GetSliderBounds().Contains(e.location))
			part = 2;
		else if (this->GetPlusBounds().Contains(e.location))
			part = 3;

		if (part != this->hotPart)
		{
			this->hotPart = part;
			this->Invalidate();
		}
	}

	void EditorZoomPopup::OnMouseLeave()
	{
		if (this->isDragging == false && this->hotPart != 0)
		{
			this->hotPart = 0;
			this->Invalidate();
		}
	}

	bool EditorZoomPopup::OnMouseDown(const MouseEventArgs& e)
	{
		if (e.button != 1)
			return false;

		if (this->GetMinusBounds().Contains(e.location))
		{
			this->hotPart = 1;
			this->pressedPart = 1;
			this->Invalidate();
			return true;
		}

		if (this->GetPlusBounds().Contains(e.location))
		{
			this->hotPart = 3;
			this->pressedPart = 3;
			this->Invalidate();
			return true;
		}

		if (this->GetSliderBounds().Contains(e.location))
		{
			this->hotPart = 2;
			this->isDragging = true;
			this->SetValueFromX(e.location.x);
			return true;
		}

		return false;
	}

	void EditorZoomPopup::OnMouseUp(const MouseEventArgs& e)
	{
		if (this->isDragging)
		{
			this->isDragging = false;
			this->Invalidate();
			return;
		}

		int pressed = this->pressedPart;
		this->pressedPart = 0;
		if (pressed == 1 && this->GetMinusBounds().Contains(e.location))
		{
			this->value = std::max(this->minimum, this->value - 0.25f);
			this->NotifyValue();
		}
		else if (pressed == 3 && this->GetPlusBounds().Contains(e.location))
		{
			this->value = std::min(this->maximum, this->value + 0.25f);
			this->NotifyValue();
		}

		this->Invalidate();
	}

	bool EditorZoomPopup::OnMouseWheel(const MouseEventArgs& e)
	{
		this->value = std::max(this->minimum, std::min(this->maximum, this->value + (e.wheelDelta > 0 ? 0.1f : -0.1f)));
		this->NotifyValue();
		this->Invalidate();
		return true;
	}




	EditorQualityPopup::EditorQualityPopup(int selected, int frameRate, int reachedFrameRate) : selectedIndex(std::max(0, std::min(3, selected))), frameRate(frameRate)
	{
		navigatesParts = true;
		wchar_t text[128] = {};
		if (reachedFrameRate > 0)
			swprintf_s(text, Tr(L"Your monitor shows %d a second, the player reached %d").c_str(), Animator::monitorRate, reachedFrameRate);
		else
			swprintf_s(text, Tr(L"Your monitor shows %d a second").c_str(), Animator::monitorRate);
		this->rateText = text;
		for (int i = 0; i < 4; i++)
		{
			this->titles.push_back(Tr(kQualityTitles[i]));
			this->descriptions.push_back(Tr(kQualityDescriptions[i]));
		}

		this->shadowMargin = 12.0f;
		this->padding = 4.0f;
		this->cornerRadius = 8.0f;
		this->surfaceColor = this->GetPalette().flyoutBackground;
		this->UpdateSize();
	}

	float EditorQualityPopup::GetRowHeight() const
	{
		return 58.0f;
	}

	Rect EditorQualityPopup::GetRowBounds(int index) const
	{
		return Rect(this->shadowMargin + this->padding, this->shadowMargin + this->padding + index * this->GetRowHeight(), this->contentWidth - this->padding * 2.0f, this->GetRowHeight());
	}

	int EditorQualityPopup::RowAt(Point point) const
	{
		for (int i = 0; i < 4; i++)
		{
			if (this->GetRowBounds(i).Contains(point))
				return i;
		}

		return -1;
	}

	/* The first one is wider, it has a text. */
	Rect EditorQualityPopup::GetRateBounds(int index) const
	{
		const float first = 128.0f;
		const float gap = 4.0f;
		float left = this->shadowMargin + this->padding + 12.0f;
		float width = (this->contentWidth - this->padding * 2.0f - 24.0f - first - gap * (rateCount - 1)) / (rateCount - 1);
		float top = this->shadowMargin + this->padding + 4.0f * this->GetRowHeight() + 42.0f;
		return index == 0 ? Rect(left, top, first, 30.0f) : Rect(left + first + gap + (index - 1) * (width + gap), top, width, 30.0f);
	}

	int EditorQualityPopup::RateAt(Point point) const
	{
		for (int i = 0; i < rateCount; i++)
		{
			if (this->GetRateBounds(i).Contains(point))
				return i;
		}

		return -1;
	}

	void EditorQualityPopup::UpdateSize()
	{
		this->bounds.width = this->contentWidth + this->shadowMargin * 2.0f;
		this->bounds.height = this->padding * 2.0f + 4.0f * this->GetRowHeight() + 84.0f + this->shadowMargin * 2.0f;
	}

	void EditorQualityPopup::Choose(int index)
	{
		if (index < 0 || index >= 4)
			return;

		std::function<void(int)> callback = this->onChosen;
		if (this->window != nullptr)
			this->window->ClosePopup();
		if (callback)
			callback(index);
	}

	void EditorQualityPopup::ShowAt(Window* window, Point contentWindowPoint)
	{
		if (window == nullptr)
			return;

		this->bounds.x = contentWindowPoint.x - this->shadowMargin;
		this->bounds.y = contentWindowPoint.y - this->shadowMargin;
		window->OpenPopup(std::unique_ptr<Control>(this), Point(this->bounds.x, this->bounds.y));
	}

	void EditorQualityPopup::OnPaint(Graphics& graphics)
	{
		Popup::OnPaint(graphics);
		const Palette& palette = this->GetPalette();
		Color base = this->GetBackgroundColor();
		Font titleFont = Typography::GetFont(TextStyle::Body);
		Font descriptionFont = Typography::GetFont(TextStyle::Caption);

		for (int i = 0; i < 4; i++)
		{
			Rect row = this->GetRowBounds(i);
			bool hot = i == this->hotIndex;
			bool pressed = hot && i == this->pressedIndex;
			if (hot)
				graphics.FillRoundedRectangle(pressed ? palette.subtleFillTertiary : palette.subtleFillSecondary, row, 5.0f);

			if (i == this->selectedIndex)
				Rendering::DrawCheckMark(graphics, Rect(row.x + 12.0f, row.y + 9.0f, 15.0f, 15.0f), Rendering::Compose(palette.accentDefault, base), 1.8f);

			TextFormat format;
			format.vertical = VerticalAlignment::Center;
			format.singleLine = true;
			format.ellipsis = true;
			graphics.DrawText(this->titles[i], titleFont, Rect(row.x + 40.0f, row.y + 6.0f, row.width - 52.0f, 22.0f), Rendering::Compose(palette.textPrimary, base), base, format);
			graphics.DrawText(this->descriptions[i], descriptionFont, Rect(row.x + 40.0f, row.y + 29.0f, row.width - 52.0f, 18.0f), Rendering::Compose(palette.textSecondary, base), base, format);
		}


		Rect firstRate = this->GetRateBounds(0);
		Rect lastRate = this->GetRateBounds(rateCount - 1);
		graphics.FillRectangle(Rendering::Compose(palette.dividerStroke, base), Rect(this->shadowMargin, firstRate.y - 38.0f, this->contentWidth, 1.0f));
		TextFormat left;
		left.vertical = VerticalAlignment::Center;
		left.singleLine = true;
		TextFormat right = left;
		right.horizontal = TextHorizontalAlignment::Right;
		TextFormat center = left;
		center.horizontal = TextHorizontalAlignment::Center;
		graphics.DrawText(Tr(L"Frame rate"), titleFont, Rect(firstRate.x, firstRate.y - 30.0f, 160.0f, 22.0f), Rendering::Compose(palette.textPrimary, base), base, left);
		graphics.DrawText(this->rateText, descriptionFont, Rect(firstRate.x + 164.0f, firstRate.y - 30.0f, lastRate.Right() - firstRate.x - 164.0f, 22.0f), Rendering::Compose(palette.textSecondary, base), base, right);
		for (int i = 0; i < rateCount; i++)
		{
			Rect chip = this->GetRateBounds(i);
			bool isChosen = rates[i] == this->frameRate;
			Color fill = Rendering::Compose(isChosen ? palette.accentDefault : i == this->hotRate ? palette.controlFillSecondary : palette.controlFillDefault, base);
			graphics.FillRoundedRectangle(fill, chip, Rendering::controlCornerRadius);
			if (isChosen == false)
				Rendering::DrawElevationBorder(graphics, chip, Rendering::controlCornerRadius, palette.controlStrokeDefault, palette.controlStrokeSecondary, 1.0f);
			graphics.DrawText(rates[i] == 0 ? Tr(L"Like the video") : std::to_wstring(rates[i]), titleFont, chip, Rendering::Compose(isChosen ? palette.textOnAccentPrimary : palette.textPrimary, fill), fill, center);
		}
	}

	void EditorQualityPopup::OnMouseMove(const MouseEventArgs& e)
	{
		int row = this->RowAt(e.location);
		int rate = this->RateAt(e.location);
		if (row != this->hotIndex || rate != this->hotRate)
		{
			this->hotRate = rate;
			this->hotIndex = row;
			this->Invalidate();
		}
	}

	void EditorQualityPopup::OnMouseLeave()
	{
		if (this->hotIndex != -1 || this->hotRate != -1)
		{
			this->hotRate = -1;
			this->hotIndex = -1;
			this->Invalidate();
		}
	}

	bool EditorQualityPopup::OnMouseDown(const MouseEventArgs& e)
	{
		if (e.button != 1)
			return false;

		this->pressedRate = this->RateAt(e.location);
		if (this->pressedRate >= 0)
			return true;

		int row = this->RowAt(e.location);
		if (row < 0)
			return false;
		this->hotIndex = row;
		this->pressedIndex = row;
		this->Invalidate();
		return true;
	}

	void EditorQualityPopup::OnMouseUp(const MouseEventArgs& e)
	{
		int rate = this->pressedRate;
		this->pressedRate = -1;
		if (rate >= 0)
		{
			std::function<void(int)> callback = this->onRateChosen;
			if (rate != this->RateAt(e.location))
				return;
			if (this->window != nullptr)
				this->window->ClosePopup();
			if (callback)
				callback(rates[rate]);
			return;
		}

		int pressed = this->pressedIndex;
		this->pressedIndex = -1;
		if (pressed >= 0 && pressed == this->RowAt(e.location))
			this->Choose(pressed);
		else
			this->Invalidate();
	}

	bool EditorQualityPopup::OnKeyDown(const KeyEventArgs& e)
	{
		return this->NavigateParts(e);
	}




	EditorAspectPopup::EditorAspectPopup(int selected) : selectedIndex(std::max(0, std::min(10, selected)))
	{
		navigatesParts = true;
		this->items = { 0, 1, -1, 2, 3, 4, 5, 6, -1, 7, 8, 9, 10 };
		this->shadowMargin = 12.0f;
		this->padding = 4.0f;
		this->cornerRadius = 8.0f;
		this->surfaceColor = this->GetPalette().flyoutBackground;
		this->UpdateSize();
	}

	float EditorAspectPopup::GetRowHeight(int item) const
	{
		return item < 0 || item >= (int)this->items.size() || this->items[item] < 0 ? 9.0f : 32.0f;
	}

	Rect EditorAspectPopup::GetRowBounds(int item) const
	{
		float y = this->shadowMargin + this->padding;
		for (int i = 0; i < item; i++)
			y += this->GetRowHeight(i);
		return Rect(this->shadowMargin + this->padding, y, this->contentWidth - this->padding * 2.0f, this->GetRowHeight(item));
	}

	int EditorAspectPopup::ItemAt(Point point) const
	{
		for (int i = 0; i < (int)this->items.size(); i++)
		{
			if (this->items[i] >= 0 && this->GetRowBounds(i).Contains(point))
				return i;
		}

		return -1;
	}

	void EditorAspectPopup::UpdateSize()
	{
		float contentHeight = this->padding * 2.0f;
		for (int i = 0; i < (int)this->items.size(); i++)
			contentHeight += this->GetRowHeight(i);
		this->bounds.width = this->contentWidth + this->shadowMargin * 2.0f;
		this->bounds.height = contentHeight + this->shadowMargin * 2.0f;
	}

	void EditorAspectPopup::Choose(int aspect)
	{
		std::function<void(int)> callback = this->onChosen;
		if (this->window != nullptr)
			this->window->ClosePopup();
		if (callback)
			callback(aspect);
	}

	void EditorAspectPopup::ShowAt(Window* window, Point contentWindowPoint)
	{
		if (window == nullptr)
			return;

		this->bounds.x = contentWindowPoint.x - this->shadowMargin;
		this->bounds.y = contentWindowPoint.y - this->shadowMargin;
		window->OpenPopup(std::unique_ptr<Control>(this), Point(this->bounds.x, this->bounds.y));
	}

	void EditorAspectPopup::OnPaint(Graphics& graphics)
	{
		Popup::OnPaint(graphics);
		const Palette& palette = this->GetPalette();
		Color base = this->GetBackgroundColor();
		Font font = Typography::GetFont(TextStyle::Body);

		for (int i = 0; i < (int)this->items.size(); i++)
		{
			int aspect = this->items[i];
			Rect row = this->GetRowBounds(i);
			if (aspect < 0)
			{
				graphics.FillRectangle(Rendering::Compose(palette.dividerStroke, base), Rect(row.x + 8.0f, row.y + 4.0f, row.width - 16.0f, 1.0f));
				continue;
			}

			bool hot = i == this->hotItem;
			bool pressed = hot && i == this->pressedItem;
			if (hot)
				graphics.FillRoundedRectangle(pressed ? palette.subtleFillTertiary : palette.subtleFillSecondary, row, 5.0f);

			if (aspect == this->selectedIndex)
				Rendering::DrawCheckMark(graphics, Rect(row.x + 12.0f, row.y + 8.5f, 15.0f, 15.0f), Rendering::Compose(palette.accentDefault, base), 1.8f);

			TextFormat format;
			format.vertical = VerticalAlignment::Center;
			format.singleLine = true;
			format.ellipsis = true;
			graphics.DrawText(Tr(kAspectNames[aspect]), font, Rect(row.x + 38.0f, row.y, row.width - 90.0f, row.height), Rendering::Compose(palette.textPrimary, base), base, format);

			if (aspect >= 2)
			{
				float ratio = kAspectRatios[aspect];
				float iconW = 0.0f;
				float iconH = 0.0f;
				if (ratio >= 1.0f)
				{
					iconW = 22.0f;
					iconH = std::max(8.0f, std::min(16.0f, 22.0f / ratio));
				}
				else
				{
					iconH = 20.0f;
					iconW = std::max(7.0f, std::min(18.0f, 20.0f * ratio));
				}

				Rect frame(row.Right() - 14.0f - iconW, row.y + (row.height - iconH) * 0.5f, iconW, iconH);
				graphics.DrawRoundedRectangle(Rendering::Compose(palette.textSecondary, base), frame, 2.0f, 1.2f);
			}
		}
	}

	void EditorAspectPopup::OnMouseMove(const MouseEventArgs& e)
	{
		int item = this->ItemAt(e.location);
		if (item != this->hotItem)
		{
			this->hotItem = item;
			this->Invalidate();
		}
	}

	void EditorAspectPopup::OnMouseLeave()
	{
		if (this->hotItem != -1)
		{
			this->hotItem = -1;
			this->Invalidate();
		}
	}

	bool EditorAspectPopup::OnMouseDown(const MouseEventArgs& e)
	{
		if (e.button != 1)
			return false;

		int item = this->ItemAt(e.location);
		if (item < 0)
			return false;
		this->hotItem = item;
		this->pressedItem = item;
		this->Invalidate();
		return true;
	}

	void EditorAspectPopup::OnMouseUp(const MouseEventArgs& e)
	{
		int pressed = this->pressedItem;
		this->pressedItem = -1;
		if (pressed >= 0 && pressed == this->ItemAt(e.location))
			this->Choose(this->items[pressed]);
		else
			this->Invalidate();
	}




	static const wchar_t* const kHardwareDecoderTitles[8] =
	{
		L"Auto (recommended)",
		L"CUDA (NVIDIA)",
		L"D3D11VA (Direct3D 11)",
		L"DXVA2 (DirectX VA)",
		L"D3D12VA (Direct3D 12)",
		L"Quick Sync (Intel QSV)",
		L"AMD AMF",
		L"No acceleration",
	};

	static const wchar_t* const kHardwareEncoderTitles[6] =
	{
		L"Auto (recommended)",
		L"NVENC (NVIDIA)",
		L"Quick Sync (Intel QSV)",
		L"AMD AMF",
		L"Media Foundation",
		L"Software x264/x265",
	};

	/* Shortens "ffmpeg version 9.1-essentials_build-www.gyan.dev Copyright (c) ..." to the version token. */
	static std::wstring GetFfmpegShortVersion(const std::wstring& version)
	{
		std::wstring text = version;
		const std::wstring prefix = L"ffmpeg version ";
		if (text.rfind(prefix, 0) == 0)
			text = text.substr(prefix.size());
		size_t space = text.find(L' ');
		if (space != std::wstring::npos)
			text = text.substr(0, space);
		return text;
	}

	EditorAccelerationDialog::EditorAccelerationDialog(MediaHardwareDecoder decoder, MediaHardwareEncoder encoder, const MediaHardwareCapabilities& capabilities)
	{
		this->capabilities = capabilities;
		this->cornerRadius = 8.0f;
		this->padding = 20.0f;
		this->nextY = this->ContentTop();
		float left = this->ContentLeft();
		Label* title = this->Add(std::make_unique<Label>(Tr(L"Hardware acceleration"), TextStyle::Subtitle, TextLevel::Primary));
		title->SetBounds(left, this->nextY, contentWidth, 32.0f);
		this->nextY += 36.0f;

		std::wstring version = GetFfmpegShortVersion(capabilities.ffmpegVersion);
		std::wstring state = Tr(L"Graphics card: ") + capabilities.gpuName + L"  \u00B7  " + (version.empty() ? Tr(L"FFmpeg not found") : L"FFmpeg " + version);
		Label* card = this->Add(std::make_unique<Label>(state, TextStyle::Caption, TextLevel::Secondary));
		card->SetBounds(left, this->nextY, contentWidth, 18.0f);
		card->toolTipText = state;
		this->nextY += 32.0f;


		/* The order is that of the titles. */
		static const MediaHardwareDecoder decoders[] = { MediaHardwareDecoder::Auto, MediaHardwareDecoder::Cuda, MediaHardwareDecoder::D3D11VA, MediaHardwareDecoder::DXVA2, MediaHardwareDecoder::D3D12VA, MediaHardwareDecoder::Qsv, MediaHardwareDecoder::Amf, MediaHardwareDecoder::Off };
		std::vector<MediaHardwareDecoder> usableDecoders;
		std::vector<std::wstring> options;
		std::vector<std::wstring> missing;
		int selected = 0;
		for (size_t i = 0; i < std::size(decoders); i++)
		{
			std::wstring name = Tr(kHardwareDecoderTitles[i]);
			if (decoders[i] == MediaHardwareDecoder::Auto)
				name += L" \u00B7 " + this->GetAutomaticDecoder();
			else if (decoders[i] != MediaHardwareDecoder::Off && IsMediaHardwareDecoderAvailable(capabilities, decoders[i]) == false)
			{
				missing.push_back(name);
				continue;
			}
			if (decoders[i] == decoder)
				selected = (int)options.size();
			options.push_back(name);
			usableDecoders.push_back(decoders[i]);
		}
		ComboBox* decoding = this->AddChoice(Tr(L"Preview decoding"), options, missing, selected);
		decoding->onSelectedIndexChanged = [this, decoding, usableDecoders]()
		{
			if (this->onDecoderChosen)
				this->onDecoderChosen(usableDecoders[(size_t)std::max(0, decoding->GetSelectedIndex())]);
		};


		static const MediaHardwareEncoder encoders[] = { MediaHardwareEncoder::Auto, MediaHardwareEncoder::Nvenc, MediaHardwareEncoder::Qsv, MediaHardwareEncoder::Amf, MediaHardwareEncoder::MediaFoundation, MediaHardwareEncoder::Software };
		std::vector<MediaHardwareEncoder> usableEncoders;
		options.clear();
		missing.clear();
		selected = 0;
		for (size_t i = 0; i < std::size(encoders); i++)
		{
			std::wstring name = Tr(kHardwareEncoderTitles[i]);
			if (encoders[i] == MediaHardwareEncoder::Auto)
				name += L" \u00B7 " + this->GetAutomaticEncoder();
			else if (IsMediaHardwareEncoderAvailable(capabilities, encoders[i], MediaVideoExportCodec::H264) == false)
			{
				missing.push_back(name);
				continue;
			}
			if (encoders[i] == encoder)
				selected = (int)options.size();
			options.push_back(name);
			usableEncoders.push_back(encoders[i]);
		}
		ComboBox* encoding = this->AddChoice(Tr(L"Encoding and export"), options, missing, selected);
		encoding->onSelectedIndexChanged = [this, encoding, usableEncoders]()
		{
			if (this->onEncoderChosen)
				this->onEncoderChosen(usableEncoders[(size_t)std::max(0, encoding->GetSelectedIndex())]);
		};


		this->nextY += 6.0f;
		Label* note = this->Add(std::make_unique<Label>(Tr(L"Changes apply to the preview and the export right away"), TextStyle::Caption, TextLevel::Secondary));
		note->SetBounds(left, this->nextY + 7.0f, contentWidth - 136.0f, 18.0f);
		note->toolTipText = note->text;
		Button* done = this->Add(std::make_unique<Button>(Tr(L"Done"), ButtonStyle::Accent));
		done->SetBounds(left + contentWidth - 120.0f, this->nextY, 120.0f, 32.0f);
		done->onClick = [this]()
		{
			if (this->window != nullptr)
				this->window->ClosePopup(this);
		};
		this->SetBounds(0.0f, 0.0f, left * 2.0f + contentWidth, this->nextY + 32.0f + this->ContentTop());
	}

	std::wstring EditorAccelerationDialog::GetAutomaticDecoder() const
	{
		if (this->capabilities.cuda)
			return L"CUDA";
		if (this->capabilities.qsv)
			return L"QSV";
		if (this->capabilities.amf)
			return L"AMF";
		if (this->capabilities.d3d11va)
			return L"D3D11VA";
		if (this->capabilities.dxva2)
			return L"DXVA2";
		if (this->capabilities.d3d12va)
			return L"D3D12VA";
		return Tr(L"software");
	}

	std::wstring EditorAccelerationDialog::GetAutomaticEncoder() const
	{
		if (this->capabilities.nvencH264)
			return L"NVENC";
		if (this->capabilities.qsvH264)
			return L"QSV";
		if (this->capabilities.amfH264)
			return L"AMF";
		if (this->capabilities.mfH264)
			return L"Media Foundation";
		return Tr(L"software");
	}

	/* A row like those of the settings. What this computer doesn't have is named below the title. */
	ComboBox* EditorAccelerationDialog::AddChoice(const std::wstring& name, const std::vector<std::wstring>& options, const std::vector<std::wstring>& missing, int selected)
	{
		std::wstring hint;
		for (const std::wstring& other : missing)
			hint += (hint.empty() ? L"" : L", ") + other;
		if (hint.empty() == false)
			hint += L" \u2014 " + Tr(L"not available");

		const float textWidth = contentWidth - boxWidth - 16.0f;
		float left = this->ContentLeft();
		float height = 32.0f;
		Label* label = this->Add(std::make_unique<Label>(name, TextStyle::Body, TextLevel::Primary));
		label->SetBounds(left, this->nextY + (hint.empty() ? 6.0f : 0.0f), textWidth, 20.0f);
		if (hint.empty() == false)
		{
			float hintHeight = std::ceil(Graphics::MeasureWrappedText(hint, Typography::GetFont(TextStyle::Caption), textWidth).height) + 2.0f;
			Label* more = this->Add(std::make_unique<Label>(hint, TextStyle::Caption, TextLevel::Secondary));
			more->wrap = true;
			more->verticalAlignment = VerticalAlignment::Top;
			more->SetBounds(left, this->nextY + 21.0f, textWidth, hintHeight);
			height = std::max(height, 21.0f + hintHeight);
		}
		ComboBox* box = this->Add(std::make_unique<ComboBox>());
		box->SetItems(options);
		box->SetSelectedIndex(selected, false);
		box->SetBounds(left + contentWidth - boxWidth, this->nextY, boxWidth, 32.0f);
		this->nextY += height + 12.0f;
		return box;
	}
}

int QuickCut::EditorZoomPopup::GetAccessiblePartCount() const
{
	return 1;
}

void QuickCut::EditorZoomPopup::DescribePart(int part, AccessibleElement& element) const
{
	element.role = AccessibleRole::Slider;
	element.name = Tr(L"Zoom");
	element.value = std::to_wstring((int)std::lround(value * 100.0f)) + L" %";
	element.hasNumber = true;
	element.number = value;
	element.minimum = minimum;
	element.maximum = maximum;
	element.step = 0.1;
	element.bounds = GetSliderBounds();
}

void QuickCut::EditorZoomPopup::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	if (action == AccessibleAction::ScrollTo)
	{
		this->activePart = 0;
		this->Invalidate();
		return;
	}
	if (action != AccessibleAction::SetNumber)
		return;
	value = (float)number;
	NotifyValue();
	Invalidate();
}

int QuickCut::EditorQualityPopup::GetAccessiblePartCount() const
{
	return (int)titles.size() + rateCount;
}

void QuickCut::EditorQualityPopup::DescribePart(int part, AccessibleElement& element) const
{
	element.role = AccessibleRole::ListItem;
	element.canClick = true;
	int rate = part - (int)titles.size();
	if (rate < 0)
	{
		element.name = titles[(size_t)part];
		element.help = descriptions[(size_t)part];
		element.selectState = part == selectedIndex ? 1 : 0;
		element.bounds = GetRowBounds(part);
		return;
	}
	element.name = Tr(L"Frame rate") + L" " + (rates[rate] == 0 ? Tr(L"Like the video") : std::to_wstring(rates[rate]));
	element.selectState = rates[rate] == frameRate ? 1 : 0;
	element.bounds = GetRateBounds(rate);
}

int QuickCut::EditorAspectPopup::GetAccessiblePartCount() const
{
	return (int)items.size();
}

void QuickCut::EditorAspectPopup::DescribePart(int part, AccessibleElement& element) const
{
	if (items[(size_t)part] < 0)
		return;
	element.role = AccessibleRole::ListItem;
	element.canClick = true;
	element.name = Tr(kAspectNames[items[(size_t)part]]);
	element.selectState = items[(size_t)part] == selectedIndex ? 1 : 0;
	element.bounds = GetRowBounds(part);
}
