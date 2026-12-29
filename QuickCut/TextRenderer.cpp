#include "TextRenderer.h"
#include "ClipRenderer.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <mutex>
#include <unordered_map>






namespace QuickCut
{
	using Gdiplus::PointF;
	using Gdiplus::RectF;

	static constexpr float pi = 3.14159265f;
	static constexpr float shapeSize = 100.0f; // The letters are kept in this size.

	/* The outline of one letter, or of a whole word where letters can't stand alone. */
	struct GlyphShape
	{
		std::vector<PointF> points;
		std::vector<BYTE> types;
		float advance = 0.0f;
		float lineHeight = 0.0f;
		float baseline = 0.0f;
	};

	struct PlacedGlyph
	{
		std::shared_ptr<const GlyphShape> shape;
		float x = 0.0f;       // Its middle.
		float y = 0.0f;
		float angle = 0.0f;
		float width = 0.0f;
		float height = 0.0f;
		float underline = 0.0f; // Its length, it reaches to the next letter.
		int line = 0;
		int word = 0;
		int letter = 0;
	};

	struct TextLayout
	{
		std::vector<PlacedGlyph> glyphs;
		std::vector<RectF> lines;
		RectF bounds;          // Of the letters.
		float textHeight = 0.0f;
		float scale = 1.0f;    // From the kept shapes to the canvas.
		int lineCount = 0;
		int wordCount = 0;
		int letterCount = 0;
		float lineHeight = 0.0f;
	};

	/* Letters that move together, as the animation wants it. */
	struct TextPiece
	{
		Gdiplus::GraphicsPath path;
		TextUnitState state;
	};




	static const std::wstring& GetSystemFont()
	{
		static const std::wstring font = L"Segoe UI";
		return font;
	}

	static Gdiplus::Color ToNative(Color color, float opacity)
	{
		return Gdiplus::Color((BYTE)std::lround(color.A() * std::max(0.0f, std::min(1.0f, opacity))), color.R(), color.G(), color.B());
	}

	/* The letters of these scripts change with their neighbors. */
	static bool IsJoinedScript(wchar_t character)
	{
		return (character >= 0x0590 && character <= 0x08FF) || (character >= 0x0900 && character <= 0x0DFF) || (character >= 0x0E00 && character <= 0x0FFF) || (character >= 0x1780 && character <= 0x18AF) || (character >= 0xFB1D && character <= 0xFEFC);
	}

	/* Belongs to the character before it: accents, the second half of an emoji and so on. */
	static bool IsContinuation(const std::wstring& text, size_t index)
	{
		wchar_t character = text[index];
		if (character >= 0xDC00 && character <= 0xDFFF)
			return true;
		if ((character >= 0x0300 && character <= 0x036F) || (character >= 0x20D0 && character <= 0x20FF) || (character >= 0xFE00 && character <= 0xFE0F) || character == 0x200D)
			return true;
		if (index > 0 && text[index - 1] == 0x200D)
			return true;
		return character == 0xD83C && index + 1 < text.size() && text[index + 1] >= 0xDFFB && text[index + 1] <= 0xDFFF;
	}

	static std::wstring ChangeCase(std::wstring text, LetterCase letterCase)
	{
		if (letterCase == LetterCase::AsTyped || text.empty())
			return text;
		if (letterCase == LetterCase::Upper)
		{
			CharUpperBuffW(text.data(), (DWORD)text.size());
			return text;
		}

		CharLowerBuffW(text.data(), (DWORD)text.size());
		for (size_t i = 0; i < text.size() && letterCase == LetterCase::Title; i++)
		{
			if (i == 0 || text[i - 1] == L' ' || text[i - 1] == L'\n' || text[i - 1] == L'-' || text[i - 1] == L'\t')
				CharUpperBuffW(&text[i], 1);
		}
		return text;
	}

	static std::shared_ptr<const GlyphShape> GetGlyphShape(const TextSettings& settings, const std::wstring& cluster)
	{
		static std::unordered_map<std::wstring, std::shared_ptr<const GlyphShape>> shapes; // For all threads.
		static std::mutex lock;
		int style = (settings.isBold ? Gdiplus::FontStyleBold : 0) | (settings.isItalic ? Gdiplus::FontStyleItalic : 0);
		std::wstring key = settings.font + L"\n" + std::to_wstring(style) + L"\n" + cluster;
		{
			std::lock_guard<std::mutex> guard(lock);
			auto known = shapes.find(key);
			if (known != shapes.end())
				return known->second;
			if (shapes.size() > 4000)
				shapes.clear();
		}

		Gdiplus::FontFamily wanted(settings.font.empty() ? GetSystemFont().c_str() : settings.font.c_str());
		Gdiplus::FontFamily fallback(L"Arial");
		const Gdiplus::FontFamily* family = wanted.GetLastStatus() == Gdiplus::Ok ? &wanted : fallback.GetLastStatus() == Gdiplus::Ok ? &fallback : Gdiplus::FontFamily::GenericSansSerif();
		if (family->IsStyleAvailable(style) == FALSE)
		{
			style = Gdiplus::FontStyleRegular;
			for (int other : { Gdiplus::FontStyleBold, Gdiplus::FontStyleItalic, Gdiplus::FontStyleBoldItalic })
			{
				if (family->IsStyleAvailable(style) == FALSE)
					style = other;
			}
		}

		std::shared_ptr<GlyphShape> shape = std::make_shared<GlyphShape>();
		float em = std::max<float>(1.0f, family->GetEmHeight(style));
		shape->lineHeight = family->GetLineSpacing(style) / em * shapeSize;
		shape->baseline = family->GetCellAscent(style) / em * shapeSize;

		Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
		format.SetFormatFlags(format.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces | Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsNoClip);
		Gdiplus::Bitmap bitmap(1, 1, PixelFormat32bppPARGB);
		Gdiplus::Graphics graphics(&bitmap);
		graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
		Gdiplus::Font font(family, shapeSize, style, Gdiplus::UnitPixel);
		RectF measured;
		graphics.MeasureString(cluster.c_str(), (INT)cluster.size(), &font, PointF(0.0f, 0.0f), &format, &measured);
		shape->advance = measured.Width;

		Gdiplus::GraphicsPath path;
		path.AddString(cluster.c_str(), (INT)cluster.size(), family, style, shapeSize, PointF(0.0f, 0.0f), &format);
		int count = path.GetPointCount();
		if (count > 0)
		{
			shape->points.resize((size_t)count);
			shape->types.resize((size_t)count);
			path.GetPathPoints(shape->points.data(), count);
			path.GetPathTypes(shape->types.data(), count);
		}
		std::lock_guard<std::mutex> guard(lock);
		shapes[key] = shape;
		return shape;
	}

	/* Adds the letter with its middle at the place, turned and then moved by the matrix. */
	static void AddGlyph(Gdiplus::GraphicsPath& path, const GlyphShape& shape, const PlacedGlyph& glyph, float scale, const Gdiplus::Matrix* move)
	{
		std::vector<PointF> points = shape.points;
		std::vector<BYTE> types = shape.types;
		if (glyph.underline > 0.0f)
		{
			float top = shape.baseline + 9.0f;
			float right = glyph.underline / scale + 0.5f;
			for (PointF corner : { PointF(-0.5f, top), PointF(right, top), PointF(right, top + 6.0f), PointF(-0.5f, top + 6.0f) })
				points.push_back(corner);
			types.insert(types.end(), { (BYTE)Gdiplus::PathPointTypeStart, (BYTE)Gdiplus::PathPointTypeLine, (BYTE)Gdiplus::PathPointTypeLine, (BYTE)(Gdiplus::PathPointTypeLine | Gdiplus::PathPointTypeCloseSubpath) });
		}
		if (points.empty())
			return;

		Gdiplus::Matrix matrix;
		if (move != nullptr)
			matrix.Multiply(move);
		matrix.Translate(glyph.x, glyph.y);
		matrix.Rotate(glyph.angle);
		matrix.Scale(scale, scale);
		matrix.Translate(-shape.advance * 0.5f, -shape.lineHeight * 0.5f);
		matrix.TransformPoints(points.data(), (INT)points.size());
		Gdiplus::GraphicsPath added(points.data(), types.data(), (INT)points.size(), Gdiplus::FillModeWinding);
		path.AddPath(&added, FALSE);
	}

	static RectF Unite(const std::vector<RectF>& rects)
	{
		if (rects.empty())
			return RectF();

		RectF result = rects.front();
		for (const RectF& rect : rects)
			RectF::Union(result, result, rect);
		return result;
	}

	/* The box around a letter that can be turned. */
	static RectF GetGlyphBox(const PlacedGlyph& glyph)
	{
		float angle = glyph.angle * pi / 180.0f;
		float width = std::fabs(glyph.width * std::cos(angle)) + std::fabs(glyph.height * std::sin(angle));
		float height = std::fabs(glyph.width * std::sin(angle)) + std::fabs(glyph.height * std::cos(angle));
		return RectF(glyph.x - width * 0.5f, glyph.y - height * 0.5f, width, height);
	}




	/* Lines are wrapped where they would leave 92% of the canvas. */
	static TextLayout CreateLayout(const TimelineItem& item, float canvasWidth, float canvasHeight)
	{
		const TextSettings& settings = item.textSettings;
		TextLayout layout;
		layout.textHeight = std::max(4.0f, item.size * canvasHeight);
		layout.scale = layout.textHeight * 0.76f / shapeSize;
		bool isVertical = settings.alignment >= TextAlignment::VerticalTop;
		float spacing = settings.letterSpacing / 100.0f * layout.textHeight;
		float limit = (isVertical ? canvasHeight : canvasWidth) * 0.92f;

		struct Cluster
		{
			std::shared_ptr<const GlyphShape> shape;
			bool isSpace = false;
			float length = 0.0f;
		};

		std::vector<std::vector<Cluster>> lines;
		std::wstring text = ChangeCase(item.text.empty() ? L" " : item.text, settings.letterCase);
		text.erase(std::remove(text.begin(), text.end(), L'\r'), text.end());
		std::replace(text.begin(), text.end(), L'\t', L' ');
		float natural = GetGlyphShape(settings, L"A")->lineHeight * layout.scale;
		size_t position = 0;
		while (position <= text.size())
		{
			size_t end = std::min(text.find(L'\n', position), text.size());
			std::vector<Cluster> line;
			for (size_t i = position; i < end;)
			{
				size_t next = i + 1;
				if (IsJoinedScript(text[i]) && isVertical == false)
				{
					while (next < end && text[next] != L' ')
						next++;
				}
				else
				{
					while (next < end && IsContinuation(text, next))
						next += text[next] == 0xD83C ? 2 : 1;
				}
				next = std::min(next, end);

				Cluster cluster;
				cluster.shape = GetGlyphShape(settings, text.substr(i, next - i));
				cluster.isSpace = text[i] == L' ';
				cluster.length = (isVertical ? (cluster.isSpace ? 45.0f : 104.0f) : cluster.shape->advance) * layout.scale + spacing;
				line.push_back(cluster);
				i = next;
			}

			/* Long lines break at the last space, or inside of a word that's too long. */
			while (true)
			{
				float length = 0.0f;
				size_t count = 0;
				size_t lastSpace = 0;
				while (count < line.size() && (length + line[count].length - spacing <= limit || count == 0 || line[count].isSpace))
				{
					length += line[count].length;
					if (line[count].isSpace)
						lastSpace = count + 1;
					count++;
				}
				if (count >= line.size())
					break;
				if (lastSpace > 0)
					count = lastSpace;
				lines.push_back(std::vector<Cluster>(line.begin(), line.begin() + (std::ptrdiff_t)count));
				line.erase(line.begin(), line.begin() + (std::ptrdiff_t)count);
				while (lines.back().size() > 1 && lines.back().back().isSpace)
					lines.back().pop_back();
			}
			lines.push_back(line);
			position = end + 1;
		}

		float across = std::max(1.0f, natural * (1.0f + settings.lineSpacing / 100.0f));
		layout.lineHeight = natural;
		layout.lineCount = (int)lines.size();
		std::vector<float> lengths;
		float longest = 0.0f;
		for (const std::vector<Cluster>& line : lines)
		{
			float length = 0.0f;
			for (const Cluster& cluster : line)
				length += cluster.length;
			lengths.push_back(std::max(0.0f, length - (line.empty() ? 0.0f : spacing)));
			longest = std::max(longest, lengths.back());
		}

		int place = (int)settings.alignment % 3; // 0 = at the start, 1 = in the middle, 2 = at the end.
		int word = 0;
		for (int i = 0; i < (int)lines.size(); i++)
		{
			float along = -longest * 0.5f + (longest - lengths[(size_t)i]) * 0.5f * place;
			float side = ((float)i - (lines.size() - 1) * 0.5f) * across;
			RectF line = isVertical ? RectF(-side - natural * 0.5f, along, natural, lengths[(size_t)i]) : RectF(along, side - natural * 0.5f, lengths[(size_t)i], natural);
			if (lengths[(size_t)i] > 0.0f)
				layout.lines.push_back(line);
			bool wasSpace = true;
			for (const Cluster& cluster : lines[(size_t)i])
			{
				if (cluster.isSpace == false || (settings.isUnderlined && word > 0))
				{
					if (wasSpace && cluster.isSpace == false)
						word++;
					PlacedGlyph glyph;
					glyph.shape = cluster.shape;
					glyph.width = cluster.shape->advance * layout.scale;
					glyph.height = natural;
					glyph.underline = settings.isUnderlined == false ? 0.0f : isVertical ? glyph.width : std::max(0.0f, cluster.length);
					float middle = along + (cluster.length - spacing) * 0.5f;
					glyph.x = isVertical ? -side : middle;
					glyph.y = isVertical ? middle : side;
					glyph.line = i;
					glyph.word = word - 1;
					glyph.letter = layout.letterCount++;
					layout.glyphs.push_back(glyph);
				}
				wasSpace = cluster.isSpace;
				along += cluster.length;
			}
		}
		layout.wordCount = word;

		if (settings.isCurved && std::fabs(settings.curve) >= 1.0f && isVertical == false && longest > 0.0f)
		{
			float radius = longest / (settings.curve * pi / 180.0f);
			std::vector<RectF> boxes;
			for (PlacedGlyph& glyph : layout.glyphs)
			{
				float angle = glyph.x / radius;
				float distance = radius - glyph.y;
				glyph.x = distance * std::sin(angle);
				glyph.y = radius - distance * std::cos(angle);
				glyph.angle = angle * 180.0f / pi;
				boxes.push_back(GetGlyphBox(glyph));
			}

			/* The text stays where it was, its middle is the one of what's visible. */
			RectF box = Unite(boxes);
			for (PlacedGlyph& glyph : layout.glyphs)
			{
				glyph.x -= box.X + box.Width * 0.5f;
				glyph.y -= box.Y + box.Height * 0.5f;
			}
			layout.lines = { RectF(-box.Width * 0.5f, -box.Height * 0.5f, box.Width, box.Height) };
		}

		if (layout.lines.empty())
			layout.lines.push_back(RectF(-layout.textHeight * 0.5f, -natural * 0.5f, layout.textHeight, natural));
		layout.bounds = Unite(layout.lines);
		return layout;
	}

	static RectF GetBackgroundBox(const TextSettings& settings, const RectF& area, float textHeight)
	{
		float wide = settings.backgroundWidth / 100.0f * textHeight * 1.8f;
		float high = settings.backgroundHeight / 100.0f * textHeight * 0.9f;
		float x = (settings.backgroundX - 50.0f) / 50.0f * textHeight;
		float y = (settings.backgroundY - 50.0f) / 50.0f * textHeight;
		return RectF(area.X - wide + x, area.Y - high + y, area.Width + wide * 2.0f, area.Height + high * 2.0f);
	}

	static RectF GetBubbleBox(const TextSettings& settings, const RectF& area, float textHeight)
	{
		const TextBubbleInfo& info = GetTextBubbles()[(size_t)settings.bubble];
		RectF box(area.X - info.width * textHeight, area.Y - info.height * textHeight, area.Width + info.width * textHeight * 2.0f, area.Height + info.height * textHeight * 2.0f);
		std::wstring name = info.name;
		if (name == L"Circle" || name == L"Heart")
		{
			float side = std::max(box.Width, box.Height);
			box = RectF(box.X + (box.Width - side) * 0.5f, box.Y + (box.Height - side) * 0.5f, side, side);
		}
		return box;
	}




	static void AddRounded(Gdiplus::GraphicsPath& path, const RectF& rect, float radius)
	{
		float diameter = std::min(radius * 2.0f, std::min(rect.Width, rect.Height));
		if (diameter < 1.0f)
		{
			path.AddRectangle(rect);
			return;
		}

		path.StartFigure();
		path.AddArc(rect.X, rect.Y, diameter, diameter, 180.0f, 90.0f);
		path.AddArc(rect.GetRight() - diameter, rect.Y, diameter, diameter, 270.0f, 90.0f);
		path.AddArc(rect.GetRight() - diameter, rect.GetBottom() - diameter, diameter, diameter, 0.0f, 90.0f);
		path.AddArc(rect.X, rect.GetBottom() - diameter, diameter, diameter, 90.0f, 90.0f);
		path.CloseFigure();
	}

	static void AddPolygon(Gdiplus::GraphicsPath& path, const std::vector<PointF>& points)
	{
		path.AddPolygon(points.data(), (INT)points.size());
	}

	/* The order is the one of GetTextBubbles. */
	static void PaintBubble(Gdiplus::Graphics& graphics, int bubble, const RectF& box, float textHeight, Color color)
	{
		Gdiplus::SolidBrush fill(ToNative(color, 1.0f));
		Gdiplus::Pen pen(ToNative(color, 1.0f), textHeight * 0.06f);
		pen.SetLineJoin(Gdiplus::LineJoinRound);
		Gdiplus::GraphicsPath path(Gdiplus::FillModeWinding);
		float x = box.X;
		float y = box.Y;
		float right = box.GetRight();
		float bottom = box.GetBottom();
		float middleX = x + box.Width * 0.5f;
		float middleY = y + box.Height * 0.5f;
		float h = textHeight;
		Color dark = Color::FromArgb(255, (BYTE)(color.R() * 0.62f), (BYTE)(color.G() * 0.62f), (BYTE)(color.B() * 0.62f));
		Gdiplus::SolidBrush shade(ToNative(dark, 1.0f));

		switch (bubble)
		{
			case 1:
				AddRounded(path, box, h * 0.4f);
				AddPolygon(path, { PointF(x + h * 0.5f, bottom - h * 0.2f), PointF(x + h * 1.15f, bottom - h * 0.2f), PointF(x + h * 0.35f, bottom + h * 0.45f) });
				break;

			case 2:
				path.AddEllipse(box);
				AddPolygon(path, { PointF(middleX - h * 0.75f, bottom - h * 0.22f), PointF(middleX - h * 0.05f, bottom - h * 0.18f), PointF(middleX - h * 0.8f, bottom + h * 0.45f) });
				break;

			case 3:
			case 19:
			{
				/* Circles around an ellipse, more of them on a longer text. */
				path.AddEllipse(RectF(x + h * 0.25f, y + h * 0.2f, box.Width - h * 0.5f, box.Height - h * 0.4f));
				float around = (box.Width + box.Height) * 1.6f;
				int count = std::max(7, (int)(around / (h * 0.95f)));
				for (int i = 0; i < count; i++)
				{
					float angle = i * 2.0f * pi / count;
					float radius = h * (i % 2 == 0 ? 0.5f : 0.42f);
					path.AddEllipse(middleX + std::cos(angle) * (box.Width * 0.5f - h * 0.4f) - radius, middleY + std::sin(angle) * (box.Height * 0.5f - h * 0.35f) - radius, radius * 2.0f, radius * 2.0f);
				}
				if (bubble == 3)
				{
					path.AddEllipse(x + h * 0.35f, bottom + h * 0.05f, h * 0.34f, h * 0.3f);
					path.AddEllipse(x + h * 0.08f, bottom + h * 0.38f, h * 0.2f, h * 0.17f);
				}
				break;
			}

			case 4:
			{
				std::vector<PointF> corners;
				int count = std::max(12, (int)((box.Width + box.Height) / (h * 0.55f)));
				for (int i = 0; i < count * 2; i++)
				{
					float angle = i * pi / count;
					float size = i % 2 == 0 ? 1.0f : 0.8f;
					corners.push_back(PointF(middleX + std::cos(angle) * box.Width * 0.5f * size, middleY + std::sin(angle) * box.Height * 0.5f * size));
				}
				AddPolygon(path, corners);
				break;
			}

			case 5:
				AddRounded(path, box, h * 0.55f);
				path.AddPie(RectF(right - h * 0.75f, bottom - h * 0.62f, h * 1.0f, h * 0.62f), 0.0f, 110.0f);
				break;

			case 6: AddRounded(path, box, h * 0.12f); break;
			case 7: graphics.DrawRectangle(&pen, box); return;

			case 8:
			{
				graphics.DrawRectangle(&pen, box);
				Gdiplus::Pen thin(ToNative(color, 1.0f), h * 0.025f);
				float inset = h * 0.13f;
				graphics.DrawRectangle(&thin, RectF(x + inset, y + inset, box.Width - inset * 2.0f, box.Height - inset * 2.0f));
				return;
			}

			case 9:
			{
				float length = std::min(h * 0.6f, std::min(box.Width, box.Height) * 0.4f);
				PointF first[] = { PointF(x, y + length), PointF(x, y), PointF(x + length, y) };
				PointF second[] = { PointF(right - length, y), PointF(right, y), PointF(right, y + length) };
				PointF third[] = { PointF(right, bottom - length), PointF(right, bottom), PointF(right - length, bottom) };
				PointF fourth[] = { PointF(x + length, bottom), PointF(x, bottom), PointF(x, bottom - length) };
				graphics.DrawLines(&pen, first, 3);
				graphics.DrawLines(&pen, second, 3);
				graphics.DrawLines(&pen, third, 3);
				graphics.DrawLines(&pen, fourth, 3);
				return;
			}

			case 10:
			{
				float tail = h * 0.75f;
				float drop = h * 0.2f;
				for (float side : { -1.0f, 1.0f })
				{
					float edge = side < 0.0f ? x : right;
					PointF end[] = { PointF(edge, y + drop), PointF(edge - side * tail, y + drop), PointF(edge - side * tail, bottom + drop), PointF(edge, bottom + drop), PointF(edge - side * h * 0.3f, middleY + drop) };
					graphics.FillPolygon(&shade, end, 5);
				}
				path.AddRectangle(RectF(x + h * 0.4f, y, box.Width - h * 0.8f, box.Height));
				break;
			}

			case 11: AddPolygon(path, { PointF(x, y), PointF(right, y), PointF(right - h * 0.4f, middleY), PointF(right, bottom), PointF(x, bottom), PointF(x + h * 0.4f, middleY) }); break;

			case 12:
			{
				AddPolygon(path, { PointF(x + box.Height * 0.5f, y), PointF(right, y), PointF(right, bottom), PointF(x + box.Height * 0.5f, bottom), PointF(x, middleY) });
				graphics.FillPath(&fill, &path);
				Gdiplus::SolidBrush hole(Gdiplus::Color(110, 0, 0, 0));
				graphics.FillEllipse(&hole, x + box.Height * 0.32f, middleY - h * 0.1f, h * 0.2f, h * 0.2f);
				return;
			}

			case 13:
			{
				/* A round bite on the left and the right. */
				float radius = std::min(h * 0.3f, box.Height * 0.3f);
				path.AddLine(x, y, right, y);
				path.AddArc(right - radius, middleY - radius, radius * 2.0f, radius * 2.0f, 270.0f, -180.0f);
				path.AddLine(right, bottom, x, bottom);
				path.AddArc(x - radius, middleY - radius, radius * 2.0f, radius * 2.0f, 90.0f, -180.0f);
				path.CloseFigure();
				break;
			}

			case 14:
			{
				/* Uneven strokes of a wide brush. */
				static const float starts[6] = { 0.05f, 0.0f, 0.03f, 0.01f, 0.06f, 0.02f };
				static const float ends[6] = { 0.94f, 0.99f, 0.96f, 1.0f, 0.93f, 0.97f };
				float step = box.Height / 6.0f;
				for (int i = 0; i < 6; i++)
					AddRounded(path, RectF(x + box.Width * starts[i], y + step * i - step * 0.12f, box.Width * (ends[i] - starts[i]), step * 1.24f), step * 0.6f);
				break;
			}

			case 15:
				AddPolygon(path, { PointF(x + h * 0.08f, y + box.Height * 0.34f), PointF(right, y + box.Height * 0.28f), PointF(right - h * 0.1f, bottom - box.Height * 0.06f), PointF(x, bottom) });
				break;

			case 16: AddRounded(path, RectF(x, bottom - h * 0.13f, box.Width, h * 0.13f), h * 0.065f); break;
			case 17: path.AddEllipse(box); break;

			case 18:
			{
				float half = box.Width * 0.5f;
				path.StartFigure();
				path.AddBezier(middleX, middleY + half * 0.92f, middleX - half * 1.5f, middleY - half * 0.05f, middleX - half * 0.85f, middleY - half * 1.25f, middleX, middleY - half * 0.42f);
				path.AddBezier(middleX, middleY - half * 0.42f, middleX + half * 0.85f, middleY - half * 1.25f, middleX + half * 1.5f, middleY - half * 0.05f, middleX, middleY + half * 0.92f);
				path.CloseFigure();
				break;
			}

			case 20:
			{
				float fold = std::min(h * 0.5f, std::min(box.Width, box.Height) * 0.4f);
				AddPolygon(path, { PointF(x, y), PointF(right, y), PointF(right, bottom - fold), PointF(right - fold, bottom), PointF(x, bottom) });
				graphics.FillPath(&fill, &path);
				PointF corner[] = { PointF(right, bottom - fold), PointF(right - fold, bottom - fold), PointF(right - fold, bottom) };
				graphics.FillPolygon(&shade, corner, 3);
				return;
			}

			case 21: AddPolygon(path, { PointF(x, y), PointF(right - box.Height * 0.5f, y), PointF(right, middleY), PointF(right - box.Height * 0.5f, bottom), PointF(x, bottom) }); break;

			default:
			{
				graphics.FillRectangle(&fill, box);
				Gdiplus::SolidBrush light(Gdiplus::Color(235, 255, 255, 255));
				float size = h * 0.17f;
				int count = std::max(3, (int)(box.Width / (size * 2.1f)));
				for (int i = 0; i < count; i++)
				{
					float left = x + box.Width * (i + 0.5f) / count - size * 0.5f;
					for (float top : { y + h * 0.12f, bottom - h * 0.12f - size })
					{
						Gdiplus::GraphicsPath hole;
						AddRounded(hole, RectF(left, top, size, size), size * 0.25f);
						graphics.FillPath(&light, &hole);
					}
				}
				return;
			}
		}
		graphics.FillPath(&fill, &path);
	}




	/* Three times the mean of the neighbors comes close to a real blur. The buffer has one or four bytes per pixel. */
	static void BlurBytes(std::vector<BYTE>& bytes, int width, int height, int channels, int radius)
	{
		if (radius < 1 || width < 2 || height < 2)
			return;

		auto pass = [&](BYTE* start, int count, int step, BYTE* line)
		{
			for (int channel = 0; channel < channels; channel++)
			{
				BYTE* values = start + channel;
				int size = radius * 2 + 1;
				int sum = 0;
				auto get = [&](int index) { return index < 0 || index >= count ? 0 : (int)values[(size_t)index * step]; };
				for (int i = -radius; i <= radius; i++)
					sum += get(i);
				for (int i = 0; i < count; i++)
				{
					line[(size_t)i] = (BYTE)(sum / size);
					sum += get(i + radius + 1) - get(i - radius);
				}
				for (int i = 0; i < count; i++)
					values[(size_t)i * step] = line[(size_t)i];
			}
		};
		for (int round = 0; round < 3; round++)
		{
			ForEachRow(height, [&](int first, int last)
			{
				std::vector<BYTE> line((size_t)width * channels);
				for (int y = first; y < last; y++)
					pass(bytes.data() + (size_t)y * width * channels, width, channels, line.data());
			});
			ForEachRow(width, [&](int first, int last)
			{
				std::vector<BYTE> line((size_t)height * channels);
				for (int x = first; x < last; x++)
					pass(bytes.data() + (size_t)x * channels, height, width * channels, line.data());
			});
		}
	}

	static float GetScale(Gdiplus::Graphics& graphics)
	{
		Gdiplus::Matrix matrix;
		graphics.GetTransform(&matrix);
		Gdiplus::REAL m[6] = {};
		matrix.GetElements(m);
		return std::max(0.01f, std::sqrt(std::fabs(m[0] * m[3] - m[1] * m[2])));
	}

	/* The shape in one color with soft edges, or as light that shines away from the center. It's calculated small, nobody sees that behind the blur. */
	static void PaintSoftShape(Gdiplus::Graphics& graphics, const Gdiplus::GraphicsPath& path, float lineWidth, float radius, bool isRays, PointF rayCenter, Color color, float strength)
	{
		RectF area;
		if (path.GetPointCount() == 0 || path.GetBounds(&area) != Gdiplus::Ok || area.Width <= 0.0f)
			return;

		float margin = radius * (isRays ? 3.2f : 2.6f) + lineWidth + 2.0f;
		area.Inflate(margin, margin);
		float scale = GetScale(graphics);
		scale *= std::min(1.0f, 5.0f / std::max(0.01f, radius * scale));
		scale = std::min(scale, 1600.0f / std::max(area.Width, area.Height));
		int width = std::max(2, (int)std::ceil(area.Width * scale));
		int height = std::max(2, (int)std::ceil(area.Height * scale));
		std::vector<BYTE> smallPixels((size_t)width * height * 4);
		{
			Gdiplus::Bitmap bitmap(width, height, width * 4, PixelFormat32bppPARGB, smallPixels.data());
			Gdiplus::Graphics reduced(&bitmap);
			reduced.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
			reduced.ScaleTransform(width / area.Width, height / area.Height);
			reduced.TranslateTransform(-area.X, -area.Y);
			Gdiplus::SolidBrush brush(Gdiplus::Color(255, 255, 255, 255));
			reduced.FillPath(&brush, &path);
			if (lineWidth > 0.0f)
			{
				Gdiplus::Pen pen(Gdiplus::Color(255, 255, 255, 255), lineWidth);
				pen.SetLineJoin(Gdiplus::LineJoinRound);
				reduced.DrawPath(&pen, &path);
			}
			reduced.Flush(Gdiplus::FlushIntentionSync);
		}

		std::vector<BYTE> mask((size_t)width * height);
		for (size_t i = 0; i < mask.size(); i++)
			mask[i] = smallPixels[i * 4 + 3];
		if (isRays)
		{
			const int steps = 28;
			float centerX = (rayCenter.X - area.X) * scale;
			float centerY = (rayCenter.Y - area.Y) * scale;
			float reach = std::min(0.7f, radius * 3.0f / std::max(area.Width * 0.5f, area.Height));
			std::vector<BYTE> source = mask;
			ForEachRow(height, [&](int first, int last)
			{
				for (int y = first; y < last; y++)
				{
					for (int x = 0; x < width; x++)
					{
						float sum = 0.0f;
						for (int i = 0; i < steps; i++)
						{
							float part = (float)i / steps;
							int fromX = (int)(centerX + (x - centerX) * (1.0f - reach * part));
							int fromY = (int)(centerY + (y - centerY) * (1.0f - reach * part));
							if (fromX >= 0 && fromY >= 0 && fromX < width && fromY < height)
								sum += source[(size_t)fromY * width + fromX] * (1.0f - part);
						}
						mask[(size_t)y * width + x] = (BYTE)std::min(255.0f, sum * 2.0f / steps);
					}
				}
			});
			BlurBytes(mask, width, height, 1, 1);
		}
		else
			BlurBytes(mask, width, height, 1, std::max(1, (int)std::lround(radius * scale * 0.6f)));

		/* The soft mask is made small and then enlarged here, not by GDI+: its scaled DrawImage is many times slower than a one-to-one copy. */
		float deviceScale = std::max(0.01f, GetScale(graphics));
		int fullWidth = std::max(2, (int)std::ceil(area.Width * deviceScale));
		int fullHeight = std::max(2, (int)std::ceil(area.Height * deviceScale));
		if (fullWidth > 16384 || fullHeight > 16384)
			return;
		std::vector<BYTE> pixels((size_t)fullWidth * fullHeight * 4);
		float opacity = color.A() / 255.0f;
		float stepX = (float)width / fullWidth;
		float stepY = (float)height / fullHeight;
		const BYTE* smallMask = mask.data();
		ForEachRow(fullHeight, [&](int first, int last)
		{
			for (int y = first; y < last; y++)
			{
				float fy = (y + 0.5f) * stepY - 0.5f;
				int y0 = (int)std::floor(fy);
				float ty = fy - y0;
				int y1 = std::min(height - 1, std::max(0, y0 + 1));
				y0 = std::max(0, std::min(height - 1, y0));
				const BYTE* row0 = smallMask + (size_t)y0 * width;
				const BYTE* row1 = smallMask + (size_t)y1 * width;
				BYTE* target = pixels.data() + (size_t)y * fullWidth * 4;
				for (int x = 0; x < fullWidth; x++)
				{
					float fx = (x + 0.5f) * stepX - 0.5f;
					int x0 = (int)std::floor(fx);
					float tx = fx - x0;
					int x1 = std::min(width - 1, std::max(0, x0 + 1));
					x0 = std::max(0, std::min(width - 1, x0));
					float top = row0[x0] + (row0[x1] - row0[x0]) * tx;
					float bottom = row1[x0] + (row1[x1] - row1[x0]) * tx;
					float value = (top + (bottom - top) * ty) / 255.0f;
					float alpha = std::min(1.0f, value * strength) * opacity;
					target[x * 4] = (BYTE)(color.B() * alpha + 0.5f);
					target[x * 4 + 1] = (BYTE)(color.G() * alpha + 0.5f);
					target[x * 4 + 2] = (BYTE)(color.R() * alpha + 0.5f);
					target[x * 4 + 3] = (BYTE)(255.0f * alpha + 0.5f);
				}
			}
		});
		Gdiplus::Bitmap result(fullWidth, fullHeight, fullWidth * 4, PixelFormat32bppPARGB, pixels.data());
		graphics.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
		graphics.DrawImage(&result, RectF(area.X, area.Y, fullWidth / deviceScale, fullHeight / deviceScale), 0.0f, 0.0f, (Gdiplus::REAL)fullWidth, (Gdiplus::REAL)fullHeight, Gdiplus::UnitPixel);
	}

	static Color GetHueColor(float hue)
	{
		float place = std::fmod(std::fmod(hue, 360.0f) + 360.0f, 360.0f) / 60.0f;
		auto get = [place](float offset)
		{
			float distance = std::fabs(std::fmod(place + offset, 6.0f) - 3.0f) - 1.0f;
			return (BYTE)std::lround(255.0f * (0.3f + 0.7f * std::max(0.0f, std::min(1.0f, distance))));
		};
		return Color::FromArgb(255, get(0.0f), get(4.0f), get(2.0f));
	}

	static Color MixWithWhite(Color color, float part)
	{
		auto mix = [part](int value) { return (BYTE)std::lround(value + (255 - value) * std::max(0.0f, std::min(1.0f, part))); };
		return Color::FromArgb((BYTE)color.A(), mix(color.R()), mix(color.G()), mix(color.B()));
	}

	/* Every line gets the whole gradient when it goes downwards. */
	static std::unique_ptr<Gdiplus::Brush> CreateEffectBrush(const TextEffectInfo& effect, const TextLayout& layout, float opacity)
	{
		RectF area = layout.bounds;
		if (effect.angle == 90.0f && effect.pattern != 1)
			area = RectF(area.X, layout.lines.front().Y + layout.lineHeight * 0.16f, std::max(1.0f, area.Width), layout.lineHeight * 0.68f);
		if (effect.pattern == 1)
			area = RectF(area.X, area.Y, layout.textHeight * 0.22f, layout.textHeight * 0.22f);
		if (effect.angle == 90.0f && layout.lines.size() > 1 && effect.pattern != 1)
		{
			/* The brush repeats itself, so it has to be as high as the way from one line to the next. */
			float distance = layout.lines[1].Y - layout.lines[0].Y;
			if (distance > 1.0f)
				area = RectF(area.X, layout.lines.front().Y, area.Width, distance);
		}
		area.Width = std::max(1.0f, area.Width);
		area.Height = std::max(1.0f, area.Height);

		auto brush = std::make_unique<Gdiplus::LinearGradientBrush>(area, Gdiplus::Color(255, 255, 255, 255), Gdiplus::Color(255, 0, 0, 0), effect.angle, FALSE);
		std::vector<Gdiplus::Color> colors;
		std::vector<Gdiplus::REAL> places;
		int count = (int)effect.colors.size();
		bool isHard = effect.pattern == 1 || effect.pattern == 3;
		for (int i = 0; i < count; i++)
		{
			Gdiplus::Color color = ToNative(ToColor(effect.colors[(size_t)i]), opacity);
			if (isHard)
			{
				colors.push_back(color);
				places.push_back(i == 0 ? 0.0f : (float)i / count + 0.004f);
				colors.push_back(color);
				places.push_back(i + 1 == count ? 1.0f : (float)(i + 1) / count);
				continue;
			}
			colors.push_back(color);
			places.push_back(count > 1 ? (float)i / (count - 1) : 0.0f);
		}
		brush->SetInterpolationColors(colors.data(), places.data(), (INT)colors.size());
		brush->SetWrapMode(effect.angle == 90.0f && layout.lines.size() > 1 ? Gdiplus::WrapModeTile : effect.pattern == 1 ? Gdiplus::WrapModeTile : Gdiplus::WrapModeTileFlipXY);
		return brush;
	}




	/* Which animation runs at this time, and how far it is. */
	static bool GetRunningAnimation(const TextSettings& settings, double seconds, double duration, TextAnimationKind& kind, int& animation, float& part)
	{
		if (seconds < 0.0)
			return false;

		double in = settings.animations[0] > 0 ? std::min((double)settings.animationSeconds[0], duration) : 0.0;
		double out = settings.animations[1] > 0 ? std::min((double)settings.animationSeconds[1], duration - in) : 0.0;
		if (in > 0.0 && seconds < in)
		{
			kind = TextAnimationKind::In;
			part = (float)(seconds / in);
		}
		else if (out > 0.0 && seconds > duration - out)
		{
			kind = TextAnimationKind::Out;
			part = (float)std::max(0.0, (duration - seconds) / out);
		}
		else if (settings.animations[2] > 0)
		{
			double round = std::max(0.1, (double)settings.animationSeconds[2]);
			kind = TextAnimationKind::Loop;
			part = (float)(std::fmod(seconds - in, round) / round);
		}
		else
			return false;

		animation = settings.animations[(int)kind];
		return true;
	}

	/* When the words are said. Nobody has listened to a text that was typed in, there every letter takes the same time. */
	static std::vector<std::pair<float, float>> GetSpokenTimes(const TimelineItem& item, const TextLayout& layout)
	{
		if ((int)item.wordTimes.size() == layout.wordCount)
			return item.wordTimes;

		std::vector<int> letters((size_t)std::max(1, layout.wordCount), 1);
		int sum = (int)letters.size();
		for (const PlacedGlyph& glyph : layout.glyphs)
		{
			if (glyph.word < 0 || glyph.word >= (int)letters.size())
				continue;
			letters[(size_t)glyph.word]++;
			sum++;
		}

		std::vector<std::pair<float, float>> times;
		float time = 0.0f;
		for (int count : letters)
		{
			float length = (float)item.durationSeconds * 0.92f * count / sum;
			times.push_back({ time, time + length });
			time += length;
		}
		return times;
	}

	/* What stays the same during the whole animation is the text of the first pieces, so a piece is a letter, a word, a line or everything. */
	static std::vector<std::unique_ptr<TextPiece>> CreatePieces(const TextLayout& layout, const TextSettings& settings, TextUnit unit, const std::function<TextUnitState(int, int)>& getState)
	{
		std::vector<std::unique_ptr<TextPiece>> pieces;
		int count = unit == TextUnit::Letter ? layout.letterCount : unit == TextUnit::Word ? layout.wordCount : unit == TextUnit::Line ? layout.lineCount : 1;
		std::vector<std::vector<const PlacedGlyph*>> groups((size_t)std::max(1, count));
		for (const PlacedGlyph& glyph : layout.glyphs)
			groups[(size_t)(unit == TextUnit::Letter ? glyph.letter : unit == TextUnit::Word ? glyph.word : unit == TextUnit::Line ? glyph.line : 0)].push_back(&glyph);

		for (int i = 0; i < (int)groups.size(); i++)
		{
			const std::vector<const PlacedGlyph*>& group = groups[(size_t)i];
			TextUnitState state = getState(i, count);
			if (group.empty() || (state.opacity <= 0.004f && state.isCursor == false))
				continue;

			std::vector<RectF> boxes;
			for (const PlacedGlyph* glyph : group)
				boxes.push_back(GetGlyphBox(*glyph));
			RectF box = Unite(boxes);
			PointF center(box.X + box.Width * 0.5f, box.Y + box.Height * 0.5f);
			Gdiplus::Matrix move;
			move.Translate(center.X + state.x * layout.textHeight, center.Y + state.y * layout.textHeight);
			move.Rotate(state.rotation);
			move.Scale(state.scaleX, state.scaleY);
			move.Translate(-center.X, -center.Y);

			std::unique_ptr<TextPiece> piece = std::make_unique<TextPiece>();
			piece->path.SetFillMode(Gdiplus::FillModeWinding);
			piece->state = state;
			for (const PlacedGlyph* glyph : group)
			{
				if (state.opacity <= 0.004f)
					break;

				std::shared_ptr<const GlyphShape> shape = glyph->shape;
				if (state.swap > 0)
					shape = GetGlyphShape(settings, std::wstring(1, (wchar_t)(L'A' + state.swap % 26)));
				AddGlyph(piece->path, *shape, *glyph, layout.scale, &move);
			}
			if (state.isCursor)
			{
				const PlacedGlyph& last = *group.back();
				float x = last.width * 0.5f + layout.textHeight * 0.05f;
				if (state.opacity <= 0.004f)
					x = -last.width * 0.5f;
				Gdiplus::GraphicsPath cursor;
				cursor.AddRectangle(RectF(x, -layout.textHeight * 0.38f, layout.textHeight * 0.06f, layout.textHeight * 0.76f));
				Gdiplus::Matrix place;
				place.Translate(last.x, last.y);
				place.Rotate(last.angle);
				cursor.Transform(&place);
				piece->path.AddPath(&cursor, FALSE);
				piece->state.opacity = 1.0f;
			}

			/* Pieces that look the same are painted together. */
			if (pieces.empty() == false)
			{
				const TextUnitState& before = pieces.back()->state;
				bool isSame = before.isColored == false && state.isColored == false && before.isSpoken == state.isSpoken && std::fabs(before.opacity - piece->state.opacity) < 0.002f && before.white == state.white && before.shift == state.shift;
				if (isSame)
				{
					pieces.back()->path.AddPath(&piece->path, FALSE);
					continue;
				}
			}
			pieces.push_back(std::move(piece));
		}

		return pieces;
	}
}




QuickCut::TextUnitState QuickCut::GetWholeItemState(const TextSettings& settings, double localSeconds, double durationSeconds)
{
	TextAnimationKind kind = TextAnimationKind::In;
	int animation = 0;
	float part = 1.0f;
	if (GetRunningAnimation(settings, localSeconds, durationSeconds, kind, animation, part) == false)
		return TextUnitState();
	return GetTextUnitState(kind, animation, part, 0, 1);
}

bool QuickCut::IsTextAnimatedInParts(const TextSettings& settings, double localSeconds, double durationSeconds)
{
	TextAnimationKind kind = TextAnimationKind::In;
	int animation = 0;
	float part = 1.0f;
	return GetRunningAnimation(settings, localSeconds, durationSeconds, kind, animation, part) && GetTextAnimations(kind)[(size_t)animation].unit != TextUnit::Whole;
}

void QuickCut::PaintAsLayer(Gdiplus::Graphics& graphics, float opacity, float blurRadius, const std::function<void(Gdiplus::Graphics&)>& paint)
{
	Gdiplus::GraphicsState saved = graphics.Save();
	Gdiplus::Matrix transform;
	graphics.GetTransform(&transform);
	float radius = blurRadius * GetScale(graphics);
	graphics.ResetTransform();
	RectF area;
	graphics.GetVisibleClipBounds(&area);
	area = RectF(std::floor(area.X), std::floor(area.Y), std::ceil(area.Width) + 1.0f, std::ceil(area.Height) + 1.0f);

	/* Nobody sees small details behind a blur. */
	float scale = radius > 4.0f ? 4.0f / radius : 1.0f;
	int width = (int)std::ceil(area.Width * scale);
	int height = (int)std::ceil(area.Height * scale);
	if (width > 0 && height > 0 && width <= 16384 && height <= 16384)
	{
		std::vector<BYTE> pixels((size_t)width * height * 4);
		Gdiplus::Bitmap bitmap(width, height, width * 4, PixelFormat32bppPARGB, pixels.data());
		{
			Gdiplus::Graphics layer(&bitmap);
			layer.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
			layer.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
			Gdiplus::Matrix moved;
			moved.Scale(scale, scale);
			moved.Translate(-area.X, -area.Y);
			moved.Multiply(&transform);
			layer.SetTransform(&moved);
			paint(layer);
			layer.Flush(Gdiplus::FlushIntentionSync);
		}
		if (radius > 0.5f)
			BlurBytes(pixels, width, height, 4, std::max(1, (int)std::lround(radius * scale)));

		Gdiplus::ColorMatrix alpha = { { { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, opacity, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f, 1.0f } } };
		Gdiplus::ImageAttributes attributes;
		attributes.SetColorMatrix(&alpha);
		graphics.SetInterpolationMode(scale < 1.0f ? Gdiplus::InterpolationModeBilinear : Gdiplus::InterpolationModeNearestNeighbor);
		graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
		graphics.DrawImage(&bitmap, RectF(area.X, area.Y, width / scale, height / scale), 0.0f, 0.0f, (Gdiplus::REAL)width, (Gdiplus::REAL)height, Gdiplus::UnitPixel, &attributes);
	}
	graphics.Restore(saved);
}

LightWinUI3::Rect QuickCut::GetTextBounds(const TimelineItem& item, float canvasWidth, float canvasHeight)
{
	const TextSettings& settings = item.textSettings;
	TextLayout layout = CreateLayout(item, canvasWidth, canvasHeight);
	RectF box = layout.bounds;
	float side = layout.textHeight * 0.1f;
	box.Inflate(side, 0.0f);
	if (settings.hasBackground)
		RectF::Union(box, box, GetBackgroundBox(settings, layout.bounds, layout.textHeight));
	if (settings.bubble > 0)
		RectF::Union(box, box, GetBubbleBox(settings, layout.bounds, layout.textHeight));
	float scaleX = settings.scaleX / 100.0f;
	float scaleY = (settings.isScaleUniform ? settings.scaleX : settings.scaleY) / 100.0f;
	return Rect(box.X * scaleX, box.Y * scaleY, box.Width * scaleX, box.Height * scaleY);
}

void QuickCut::PaintText(Gdiplus::Graphics& graphics, const TimelineItem& item, float canvasWidth, float canvasHeight, double localSeconds)
{
	const TextSettings& settings = item.textSettings;
	TextLayout layout = CreateLayout(item, canvasWidth, canvasHeight);
	float h = layout.textHeight;

	TextAnimationKind kind = TextAnimationKind::In;
	int animation = 0;
	float part = 1.0f;
	bool isAnimated = GetRunningAnimation(settings, localSeconds, item.durationSeconds, kind, animation, part);
	TextUnit unit = isAnimated ? GetTextAnimations(kind)[(size_t)animation].unit : TextUnit::Whole;
	TextUnitState whole;
	if (isAnimated && unit == TextUnit::Whole)
		whole = GetTextUnitState(kind, animation, part, 0, 1);

	Gdiplus::GraphicsState saved = graphics.Save();
	graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
	graphics.ScaleTransform(settings.scaleX / 100.0f, (settings.isScaleUniform ? settings.scaleX : settings.scaleY) / 100.0f);
	graphics.TranslateTransform(whole.x * h, whole.y * h);
	graphics.RotateTransform(whole.rotation);
	graphics.ScaleTransform(whole.scaleX, whole.scaleY);

	/* When only the letters move, their background fades in and out. */
	float boxOpacity = unit == TextUnit::Whole || kind == TextAnimationKind::Loop ? 1.0f : std::min(1.0f, part * 4.0f);
	if (settings.bubble > 0)
	{
		Color color = settings.bubbleColor.WithAlphaFactor(boxOpacity);
		PaintBubble(graphics, settings.bubble, GetBubbleBox(settings, layout.bounds, h), h, color);
	}
	if (settings.hasBackground && settings.backgroundOpacity > 0.0f)
	{
		Gdiplus::GraphicsPath box(Gdiplus::FillModeWinding);
		std::vector<RectF> areas = settings.backgroundShape == 1 ? layout.lines : std::vector<RectF>{ layout.bounds };
		for (const RectF& area : areas)
		{
			RectF frame = GetBackgroundBox(settings, area, h);
			AddRounded(box, frame, std::min(frame.Width, frame.Height) * 0.5f * settings.backgroundRounding / 100.0f);
		}
		Gdiplus::SolidBrush brush(ToNative(settings.backgroundColor, settings.backgroundOpacity / 100.0f * boxOpacity));
		graphics.FillPath(&brush, &box);
	}

	TextUnitState still = whole;
	still.x = still.y = still.rotation = 0.0f;
	still.scaleX = still.scaleY = 1.0f;
	still.opacity = 1.0f; // The one of the whole text was already applied, see PaintTimelineItem.
	/* The colors of the spoken words wait while the letters move by themselves. */
	bool isSpoken = settings.spokenStyle != SpokenStyle::None && localSeconds >= 0.0 && unit == TextUnit::Whole;
	std::vector<std::pair<float, float>> times = isSpoken ? GetSpokenTimes(item, layout) : std::vector<std::pair<float, float>>();
	std::vector<std::unique_ptr<TextPiece>> pieces = isSpoken ? CreatePieces(layout, settings, TextUnit::Word, [&](int index, int)
	{
		TextUnitState state = still;
		if (index >= (int)times.size())
			return state;

		const std::pair<float, float>& time = times[(size_t)index];
		if (settings.spokenStyle == SpokenStyle::Appearing)
			state.opacity *= std::max(0.0f, std::min(1.0f, ((float)localSeconds - time.first) / 0.08f + 1.0f));
		else
			state.isSpoken = localSeconds >= time.first && (settings.spokenStyle == SpokenStyle::UntilNow || localSeconds < (index + 1 < (int)times.size() ? times[(size_t)index + 1].first : time.second));
		return state;
	}) : CreatePieces(layout, settings, unit, [&](int index, int count) { return unit == TextUnit::Whole ? still : GetTextUnitState(kind, animation, part, index, count); });


	const TextEffectInfo& effect = GetTextEffects()[(size_t)std::max(0, std::min((int)GetTextEffects().size() - 1, settings.effect))];
	bool hasEffect = settings.effect > 0;
	float strokeWidth = settings.hasStroke && hasEffect == false ? settings.strokeWidth / 100.0f * 0.35f * h : 0.0f;
	float widest = hasEffect ? std::max(effect.outlineWidth, effect.outerWidth) * h : strokeWidth;
	auto stroke = [&](const Gdiplus::GraphicsPath& path, Color color, float width, float opacity)
	{
		Gdiplus::Pen pen(ToNative(color, opacity), width);
		pen.SetLineJoin(Gdiplus::LineJoinRound);
		graphics.DrawPath(&pen, &path);
	};
	auto fillMoved = [&](const Gdiplus::GraphicsPath& path, float x, float y, Color color, float opacity, float lineWidth)
	{
		graphics.TranslateTransform(x, y);
		Gdiplus::SolidBrush brush(ToNative(color, opacity));
		graphics.FillPath(&brush, &path);
		if (lineWidth > 0.0f)
			stroke(path, color, lineWidth, opacity);
		graphics.TranslateTransform(-x, -y);
	};

	for (const std::unique_ptr<TextPiece>& piece : pieces)
	{
		if (settings.hasGlow && settings.glowIntensity > 0.0f)
		{
			PointF center(layout.bounds.X + layout.bounds.Width * 0.5f - settings.glowX / 100.0f * h * 2.0f, layout.bounds.Y + layout.bounds.Height * 0.5f - settings.glowY / 100.0f * h * 2.0f);
			float x = settings.glowShape == 0 ? 0.0f : settings.glowX / 100.0f * h;
			float y = settings.glowShape == 0 ? 0.0f : settings.glowY / 100.0f * h;
			graphics.TranslateTransform(x, y);
			PaintSoftShape(graphics, piece->path, widest, std::max(0.01f, settings.glowRange / 100.0f * 0.9f) * h, settings.glowShape == 0, center, settings.glowColor.WithAlphaFactor(piece->state.opacity), 0.3f + settings.glowIntensity / 100.0f * 3.0f);
			graphics.TranslateTransform(-x, -y);
		}
		float extraGlow = piece->state.glow;
		if ((hasEffect && effect.glow != 0) || extraGlow > 0.01f)
		{
			Color color = hasEffect && effect.glow != 0 ? ToColor(effect.glow) : settings.hasGlow ? settings.glowColor : item.color;
			PaintSoftShape(graphics, piece->path, widest, 0.16f * h, false, PointF(), color.WithAlphaFactor(piece->state.opacity), (hasEffect && effect.glow != 0 ? 1.6f : 0.0f) + extraGlow * 1.6f);
		}
		if (settings.hasShadow && settings.shadowOpacity > 0.0f)
		{
			float angle = settings.shadowAngle * pi / 180.0f;
			float distance = settings.shadowDistance / 100.0f * 1.5f * h;
			float x = std::cos(angle) * distance;
			float y = -std::sin(angle) * distance;
			float opacity = settings.shadowOpacity / 100.0f * piece->state.opacity;
			if (settings.shadowBlur < 0.5f)
				fillMoved(piece->path, x, y, settings.shadowColor, opacity, widest);
			else
			{
				graphics.TranslateTransform(x, y);
				PaintSoftShape(graphics, piece->path, widest, settings.shadowBlur / 100.0f * 0.8f * h, false, PointF(), settings.shadowColor.WithAlphaFactor(opacity), 1.15f);
				graphics.TranslateTransform(-x, -y);
			}
		}
	}

	for (const std::unique_ptr<TextPiece>& piece : pieces)
	{
		float opacity = piece->state.opacity;
		if (hasEffect && effect.depth > 0.0f)
		{
			int steps = std::max(3, std::min(40, (int)(effect.depth * h * GetScale(graphics))));
			for (int i = steps; i >= 1; i--)
				fillMoved(piece->path, effect.depth * h * i / steps, effect.depth * h * i / steps, ToColor(effect.depthColor), opacity, widest);
		}
		if (hasEffect && effect.outerWidth > 0.0f)
			stroke(piece->path, ToColor(effect.outerOutline), effect.outerWidth * h, opacity);
		if (hasEffect && effect.outlineWidth > 0.0f)
			stroke(piece->path, ToColor(effect.outline), effect.outlineWidth * h, opacity);
		if (strokeWidth > 0.05f)
			stroke(piece->path, settings.strokeColor, strokeWidth, opacity);
	}

	for (const std::unique_ptr<TextPiece>& piece : pieces)
	{
		float opacity = piece->state.opacity;
		float shift = piece->state.shift + (hasEffect && effect.pattern == 2 ? 0.045f : 0.0f);
		if (shift > 0.003f)
		{
			fillMoved(piece->path, -shift * h, 0.0f, Color::FromArgb(255, 255, 30, 70), opacity * 0.85f, 0.0f);
			fillMoved(piece->path, shift * h, shift * h * 0.25f, Color::FromArgb(255, 20, 230, 255), opacity * 0.85f, 0.0f);
		}
		if (hasEffect && effect.colors.empty() && piece->state.isColored == false && piece->state.isSpoken == false)
			continue;

		if (hasEffect && piece->state.isColored == false && piece->state.isSpoken == false)
		{
			std::unique_ptr<Gdiplus::Brush> brush = CreateEffectBrush(effect, layout, opacity);
			graphics.FillPath(brush.get(), &piece->path);
			if (effect.pattern == 4)
			{
				static const unsigned int light[2] = { 0x96FFFFFF, 0x00FFFFFF };
				TextEffectInfo shine = { L"", { light[0], light[1], light[1] }, 90.0f, 0, 0.0f, 0, 0.0f, 0, 0.0f, 0, 0 };
				std::unique_ptr<Gdiplus::Brush> glare = CreateEffectBrush(shine, layout, opacity);
				graphics.FillPath(glare.get(), &piece->path);
			}
			if (piece->state.white > 0.01f)
				fillMoved(piece->path, 0.0f, 0.0f, Color::FromArgb(255, 255, 255, 255), opacity * piece->state.white, 0.0f);
			continue;
		}

		Color color = piece->state.isColored ? GetHueColor(piece->state.hue) : MixWithWhite(piece->state.isSpoken ? settings.spokenColor : item.color, piece->state.white);
		Gdiplus::SolidBrush brush(ToNative(color, opacity));
		graphics.FillPath(&brush, &piece->path);
	}
	graphics.Restore(saved);
}
