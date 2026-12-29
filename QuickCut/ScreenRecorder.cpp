#include "ScreenRecorder.h"

#include <windowsx.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>

#include "Core/Graphics.h"
#include "Core/Typography.h"
#include <dxgi.h>
#include "ComputerSound.h"
#include "Settings.h"
#include "Icons.h"
#include "Language.h"
#include "Media.h"






namespace QuickCut
{
	using namespace LightWinUI3;

	/* A camera or a microphone. FFmpeg gets the second name, the first one can have signs it doesn't understand. */
	struct CaptureDevice
	{
		std::wstring name;
		std::wstring id;
	};

	struct CaptureDevices
	{
		std::mutex lock;
		std::vector<CaptureDevice> cameras;
		std::vector<CaptureDevice> microphones;
		std::atomic<bool> isReady{ false };
		std::atomic<bool> isCanceled{ false };
	};




	/* Two layered windows: the frame over the whole screen and the bar. Both are left out of the recording. */
	class ScreenRecorderWindow
	{
	private:
		enum class State
		{
			Choosing,
			CountingDown,
			Recording,
			Finishing,
			Done,
		};

		enum class Part
		{
			None,
			Inside,
			New,
			TopLeft,
			Top,
			TopRight,
			Right,
			BottomRight,
			Bottom,
			BottomLeft,
			Left,
		};

		enum class Button
		{
			None,
			Grip,
			Camera,
			CameraList,
			Microphone,
			MicrophoneList,
			ComputerSound,
			FrameRate,
			Start,
			Close,
			Row, // The first row of the open list, the others follow.
		};

		struct Area
		{
			Rect bounds;
			int button = 0;
		};

		static constexpr UINT_PTR timerId = 1;
		static constexpr int smallest = 64;
		static inline const wchar_t* const className = L"QuickCutScreenRecorder";

		HWND owner = nullptr;
		HWND frame = nullptr;
		HWND bar = nullptr;
		float scale = 1.0f;
		std::wstring folder;
		RECT screen = {};            // All monitors.
		RECT area = {};              // In screen coordinates, like everything about it.
		RECT dragArea = {};
		POINT dragPoint = {};
		Part dragPart = Part::None;
		State state = State::Choosing;
		ULONGLONG stateTime = 0;
		int shownSecond = -1;

		std::vector<Area> buttons;
		int hotButton = 0;
		bool isBarMoved = false;     // By the user, then it stays where it was put.
		POINT barPlace = {};
		POINT barGrip = {};
		int openList = 0;            // CameraList or MicrophoneList.
		int camera = -1;
		int microphone = -1;
		bool hasShownDevices = false;
		std::shared_ptr<CaptureDevices> devices = std::make_shared<CaptureDevices>();

		bool hasComputerSound = true;
		int frameRate = 30;
		bool isFast = true;          // Through the graphics card, until that has failed once.
		ComputerSound computerSound;
		PROCESS_INFORMATION process = {};
		HANDLE input = nullptr;
		std::vector<std::wstring> files;

		static LRESULT CALLBACK StaticWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
		LRESULT WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
		static void Show(HWND window, POINT place, SIZE size, const std::function<void(DWORD*, Gdiplus::Bitmap&)>& paint);
		Part PartAt(POINT point) const;
		static LPCWSTR GetCursorOf(Part part);
		void DragTo(POINT point);
		RECT GetMonitorArea() const;
		void PaintFrame();
		void PaintBar();
		void OnButton(int button);
		int ButtonAt(POINT point) const;
		void SetState(State newState);
		void StartRecording();
		void StopRecording();


	public:
		bool isFinished = false;
		std::vector<std::wstring> results;
		std::wstring error;


		~ScreenRecorderWindow();

		bool Open(HWND newOwner, float newScale, const std::wstring& newFolder);
		void Tick();
	};




	/* The signs "[dshow @ ...]" come first, then the name with its kind, and in the next line the name that's always the same. */
	static void ReadDevices(const std::string& text, CaptureDevices& devices)
	{
		int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0);
		std::wstring wide((size_t)std::max(0, size), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), wide.data(), size);
		std::lock_guard<std::mutex> guard(devices.lock);
		bool isAudioPart = false;
		std::vector<CaptureDevice>* last = nullptr;
		size_t start = 0;
		while (start < wide.size())
		{
			size_t end = std::min(wide.size(), wide.find(L'\n', start));
			std::wstring line = wide.substr(start, end - start);
			start = end + 1;
			if (line.find(L"DirectShow audio devices") != std::wstring::npos)
				isAudioPart = true;
			size_t from = line.find(L'"');
			size_t to = line.rfind(L'"');
			if (from == std::wstring::npos || to <= from)
				continue;

			std::wstring name = line.substr(from + 1, to - from - 1);
			if (line.find(L"Alternative name") != std::wstring::npos)
			{
				if (last != nullptr && last->empty() == false)
					last->back().id = name;
				continue;
			}
			std::wstring kind = line.substr(to + 1);
			bool isAudio = kind.find(L"(audio") != std::wstring::npos || (kind.find(L"(video") == std::wstring::npos && isAudioPart);
			if (kind.find(L"(none") != std::wstring::npos)
			{
				last = nullptr;
				continue;
			}
			last = isAudio ? &devices.microphones : &devices.cameras;
			last->push_back({ name, name });
		}
	}

	static Rect ToRect(const RECT& rect)
	{
		return Rect((float)rect.left, (float)rect.top, (float)(rect.right - rect.left), (float)(rect.bottom - rect.top));
	}
}




QuickCut::ScreenRecorderWindow::~ScreenRecorderWindow()
{
	devices->isCanceled = true;
	if (process.hProcess != nullptr)
	{
		TerminateProcess(process.hProcess, 1);
		CloseHandle(process.hProcess);
		CloseHandle(process.hThread);
	}
	if (input != nullptr)
		CloseHandle(input);
	for (HWND window : { bar, frame })
	{
		if (window != nullptr)
		{
			SetWindowLongPtrW(window, GWLP_USERDATA, 0);
			DestroyWindow(window);
		}
	}
	if (owner != nullptr)
	{
		ShowWindow(owner, SW_RESTORE);
		SetForegroundWindow(owner);
	}
}

bool QuickCut::ScreenRecorderWindow::Open(HWND newOwner, float newScale, const std::wstring& newFolder)
{
	scale = std::max(1.0f, newScale);
	folder = newFolder;
	hasComputerSound = Settings::GetNumber(L"recordComputerSound", 1) != 0;
	frameRate = Settings::GetNumber(L"recordFrameRate", 30) == 60 ? 60 : 30;
	HINSTANCE instance = GetModuleHandleW(nullptr);
	WNDCLASSEXW windowClass = {};
	windowClass.cbSize = sizeof(windowClass);
	windowClass.lpfnWndProc = StaticWindowProc;
	windowClass.hInstance = instance;
	windowClass.lpszClassName = className;
	RegisterClassExW(&windowClass);

	screen.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
	screen.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
	screen.right = screen.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
	screen.bottom = screen.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);

	/* It starts in the middle of the monitor the program is on. */
	MONITORINFO monitor = {};
	monitor.cbSize = sizeof(monitor);
	GetMonitorInfoW(MonitorFromWindow(newOwner, MONITOR_DEFAULTTOPRIMARY), &monitor);
	int width = (monitor.rcMonitor.right - monitor.rcMonitor.left) / 2;
	int height = (monitor.rcMonitor.bottom - monitor.rcMonitor.top) / 2;
	area.left = monitor.rcMonitor.left + width / 2;
	area.top = monitor.rcMonitor.top + height / 2;
	area.right = area.left + width;
	area.bottom = area.top + height;

	const DWORD style = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW;
	frame = CreateWindowExW(style, className, L"", WS_POPUP, screen.left, screen.top, screen.right - screen.left, screen.bottom - screen.top, nullptr, nullptr, instance, this);
	bar = CreateWindowExW(style, className, L"", WS_POPUP, 0, 0, 10, 10, frame, nullptr, instance, this);
	if (frame == nullptr || bar == nullptr)
		return false;

	/* Since Windows 10 2004 a window can be left out of what's recorded. Before that the frame lies just outside of the part and isn't recorded either. */
	const DWORD excludeFromCapture = 0x11;
	for (HWND window : { frame, bar })
		SetWindowDisplayAffinity(window, excludeFromCapture);

	std::shared_ptr<CaptureDevices> found = devices;
	std::thread([found]()
	{
		std::string text;
		RunHiddenProcess(L"\"" + GetFfmpegPath() + L"\" -hide_banner -nostdin -list_devices true -f dshow -i dummy", found->isCanceled, [&text](const std::string& output) { text += output; });
		ReadDevices(text, *found);
		found->isReady = true;
	}).detach();

	owner = newOwner;
	ShowWindow(owner, SW_MINIMIZE);
	PaintFrame();
	PaintBar();
	ShowWindow(frame, SW_SHOW);
	ShowWindow(bar, SW_SHOWNOACTIVATE);
	SetForegroundWindow(frame);
	SetTimer(bar, timerId, 100, nullptr);
	return true;
}




/* The window gets the picture with the transparency of every pixel. */
void QuickCut::ScreenRecorderWindow::Show(HWND window, POINT place, SIZE size, const std::function<void(DWORD*, Gdiplus::Bitmap&)>& paint)
{
	BITMAPINFO info = {};
	info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	info.bmiHeader.biWidth = size.cx;
	info.bmiHeader.biHeight = -size.cy;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	HDC screenDC = GetDC(nullptr);
	HDC memoryDC = CreateCompatibleDC(screenDC);
	void* pixels = nullptr;
	HBITMAP section = CreateDIBSection(screenDC, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
	if (section != nullptr)
	{
		HGDIOBJ previous = SelectObject(memoryDC, section);
		{
			Gdiplus::Bitmap bitmap(size.cx, size.cy, size.cx * 4, PixelFormat32bppPARGB, (BYTE*)pixels);
			paint((DWORD*)pixels, bitmap);
		}
		POINT source = {};
		BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
		UpdateLayeredWindow(window, screenDC, &place, &size, memoryDC, &source, 0, &blend, ULW_ALPHA);
		SelectObject(memoryDC, previous);
		DeleteObject(section);
	}
	DeleteDC(memoryDC);
	ReleaseDC(nullptr, screenDC);
}

void QuickCut::ScreenRecorderWindow::PaintFrame()
{
	SIZE size = { screen.right - screen.left, screen.bottom - screen.top };
	RECT hole = area;
	OffsetRect(&hole, -screen.left, -screen.top);
	bool isChoosing = state == State::Choosing;
	Show(frame, { screen.left, screen.top }, size, [&](DWORD* pixels, Gdiplus::Bitmap& bitmap)
	{
		/* Fully transparent pixels let the mouse through, so inside there's a trace of black while the frame can be moved. */
		DWORD outside = state == State::Recording || state == State::Finishing ? 0 : 0x8C000000;
		DWORD inside = isChoosing ? 0x01000000 : 0;
		for (int y = 0; y < size.cy; y++)
		{
			DWORD* row = pixels + (size_t)y * size.cx;
			std::fill(row, row + size.cx, outside);
			if (y >= hole.top && y < hole.bottom)
				std::fill(row + hole.left, row + hole.right, inside);
		}

		Gdiplus::Graphics native(&bitmap);
		native.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		Rect box((float)hole.left, (float)hole.top, (float)(hole.right - hole.left), (float)(hole.bottom - hole.top));
		Point center(box.x + box.width * 0.5f, box.y + box.height * 0.5f);
		float line = 2.0f * scale;
		bool isRecorded = state == State::Recording || state == State::Finishing;
		Color color = isRecorded ? Color::FromArgb(255, 240, 70, 78) : Color::FromArgb(255, 255, 255, 255);
		Graphics graphics(&native);
		graphics.DrawRoundedRectangle(color, box.Inflate(line * 0.5f + 1.0f, line * 0.5f + 1.0f), 0.0f, line);
		if (state == State::CountingDown)
		{
			TextFormat format;
			format.horizontal = TextHorizontalAlignment::Center;
			float circle = 56.0f * scale;
			graphics.FillCircle(Color::FromArgb(200, 0, 0, 0), center, circle);
			graphics.DrawText(std::to_wstring(std::max(1, shownSecond)), Font(40.0f * scale, true), Rect(center.x - circle, center.y - circle, circle * 2.0f, circle * 2.0f), color, format);
		}
		if (isChoosing == false)
			return;

		/* Lines through the middle, round handles at the corners and flat ones on the sides. */
		Gdiplus::Pen dashes(Gdiplus::Color(120, 255, 255, 255), scale);
		dashes.SetDashStyle(Gdiplus::DashStyleDash);
		native.DrawLine(&dashes, center.x, box.y, center.x, box.Bottom());
		native.DrawLine(&dashes, box.x, center.y, box.Right(), center.y);
		float radius = 6.0f * scale;
		for (Point corner : { Point(box.x, box.y), Point(box.Right(), box.y), Point(box.x, box.Bottom()), Point(box.Right(), box.Bottom()) })
			graphics.FillCircle(color, corner, radius);
		float length = 26.0f * scale;
		float thickness = 6.0f * scale;
		for (float y : { box.y, box.Bottom() })
			graphics.FillRoundedRectangle(color, Rect(center.x - length * 0.5f, y - thickness * 0.5f, length, thickness), thickness * 0.5f);
		for (float x : { box.x, box.Right() })
			graphics.FillRoundedRectangle(color, Rect(x - thickness * 0.5f, center.y - length * 0.5f, thickness, length), thickness * 0.5f);

		std::wstring text = std::to_wstring(area.right - area.left) + L" \u00D7 " + std::to_wstring(area.bottom - area.top);
		Font font(9.0f * scale, false);
		float labelHeight = 22.0f * scale;
		Rect label(box.x, box.y - labelHeight - 10.0f * scale, std::ceil(Graphics::MeasureText(text, font).width) + 16.0f * scale, labelHeight);
		if (label.y < 0.0f)
			label.y = box.y + 10.0f * scale;
		graphics.FillRoundedRectangle(Color::FromArgb(230, 24, 26, 30), label, 4.0f * scale);
		TextFormat format;
		format.horizontal = TextHorizontalAlignment::Center;
		graphics.DrawText(text, font, label, color, format);
	});
}

RECT QuickCut::ScreenRecorderWindow::GetMonitorArea() const
{
	MONITORINFO monitor = {};
	monitor.cbSize = sizeof(monitor);
	GetMonitorInfoW(MonitorFromRect(&area, MONITOR_DEFAULTTONEAREST), &monitor);
	return monitor.rcMonitor;
}

/* Below the frame, above it when there's no room, and inside when there's none either. The open list grows to the other side of the bar. */
void QuickCut::ScreenRecorderWindow::PaintBar()
{
	const float barHeight = 52.0f;
	const float rowHeight = 32.0f;
	std::vector<std::wstring> rows;
	int selectedRow = 0;
	std::wstring cameraName = Tr(L"Camera off");
	std::wstring microphoneName = Tr(L"Microphone off");
	{
		std::lock_guard<std::mutex> guard(devices->lock);
		if (camera >= 0 && camera < (int)devices->cameras.size())
			cameraName = devices->cameras[(size_t)camera].name;
		if (microphone >= 0 && microphone < (int)devices->microphones.size())
			microphoneName = devices->microphones[(size_t)microphone].name;
		if (openList != 0)
		{
			const std::vector<CaptureDevice>& list = openList == (int)Button::CameraList ? devices->cameras : devices->microphones;
			rows.push_back(Tr(openList == (int)Button::CameraList ? L"Camera off" : L"Microphone off"));
			for (const CaptureDevice& device : list)
				rows.push_back(device.name);
			selectedRow = (openList == (int)Button::CameraList ? camera : microphone) + 1;
			if (list.empty())
				rows.push_back(Tr(devices->isReady ? L"Nothing was found" : L"Looking for devices..."));
		}
	}

	bool isChoosing = state == State::Choosing;
	Font font(9.0f, false);
	const float chipWidth = 168.0f;
	std::wstring startText = Tr(L"Start recording");
	float startWidth = std::ceil(Graphics::MeasureText(startText, font).width) + 44.0f;
	const float soundWidth = 38.0f;
	const float rateWidth = 58.0f;
	float width = isChoosing ? 30.0f + chipWidth * 2.0f + 8.0f + soundWidth + 4.0f + rateWidth + 8.0f + 10.0f + startWidth + 44.0f : 200.0f;
	float listHeight = rows.empty() ? 0.0f : rows.size() * rowHeight + 14.0f;
	SIZE size = { (LONG)std::ceil(width * scale), (LONG)std::ceil((barHeight + listHeight) * scale) };
	int barPixels = (int)std::ceil(barHeight * scale);
	int gap = (int)(18.0f * scale);
	RECT monitor = GetMonitorArea();
	if (isBarMoved == false)
	{
		barPlace.x = (area.left + area.right - size.cx) / 2;
		barPlace.y = area.bottom + gap;
		if (barPlace.y + barPixels > monitor.bottom)
			barPlace.y = area.top - gap - barPixels - (int)(isChoosing ? 26.0f * scale : 0.0f);
		if (barPlace.y < monitor.top)
			barPlace.y = area.bottom - gap - barPixels;
	}
	barPlace.x = std::max(monitor.left, std::min(monitor.right - size.cx, barPlace.x));
	barPlace.y = std::max(monitor.top, std::min(monitor.bottom - barPixels, barPlace.y));
	bool isListAbove = barPlace.y + size.cy > monitor.bottom;
	POINT place = { barPlace.x, isListAbove ? barPlace.y - (size.cy - barPixels) : barPlace.y };

	buttons.clear();
	Show(bar, place, size, [&](DWORD*, Gdiplus::Bitmap& bitmap)
	{
		Gdiplus::Graphics native(&bitmap);
		native.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		native.ScaleTransform(scale, scale);
		Graphics graphics(&native);
		Color back = Color::FromArgb(255, 32, 34, 39);
		Color light = Color::FromArgb(255, 235, 236, 240);
		Color dim = Color::FromArgb(255, 160, 164, 172);
		Color hot = Color::FromArgb(255, 54, 57, 64);
		Color line = Color::FromArgb(255, 62, 65, 73);
		Color red = Color::FromArgb(255, 232, 62, 70);
		float top = isListAbove ? listHeight : 0.0f;
		Rect body(0.5f, top + 0.5f, width - 1.0f, barHeight - 1.0f);
		graphics.FillRoundedRectangle(back, body, 10.0f);
		graphics.DrawRoundedRectangle(line, body, 10.0f, 1.0f);
		auto add = [this](const Rect& bounds, Button button, int index = 0) { buttons.push_back({ bounds, (int)button + index }); };
		TextFormat center;
		center.horizontal = TextHorizontalAlignment::Center;
		float middle = top + barHeight * 0.5f;

		Rect grip(2.0f, top + 2.0f, 24.0f, barHeight - 4.0f);
		add(grip, Button::Grip);
		for (int i = 0; i < 6; i++)
			graphics.FillCircle(dim, Point(11.0f + (i % 2) * 5.0f, middle - 6.0f + (i / 2) * 6.0f), 1.2f);

		float x = 30.0f;
		if (isChoosing)
		{
			auto addChip = [&](const std::wstring& name, bool isOn, EditorGlyph on, EditorGlyph off, Button button, Button list)
			{
				Rect chip(x, middle - 16.0f, chipWidth, 32.0f);
				Rect arrow(chip.Right() - 26.0f, chip.y, 26.0f, chip.height);
				Color fill = hotButton == (int)button || hotButton == (int)list || openList == (int)list ? hot : back;
				graphics.FillRoundedRectangle(fill, chip, 6.0f);
				PaintEditorGlyph(graphics, isOn ? on : off, Point(chip.x + 16.0f, middle), 18.0f, isOn ? light : dim);
				graphics.DrawText(name, font, Rect(chip.x + 30.0f, chip.y, chip.width - 58.0f, chip.height), isOn ? light : dim, fill);
				graphics.DrawLines(dim, { Point(arrow.x + 8.0f, middle - 2.0f), Point(arrow.x + 12.0f, middle + 2.0f), Point(arrow.x + 16.0f, middle - 2.0f) }, 1.3f, true);
				add(arrow, list);
				add(chip, button);
				x += chipWidth + 8.0f;
			};
			addChip(cameraName, camera >= 0, EditorGlyph::Camera, EditorGlyph::CameraOff, Button::Camera, Button::CameraList);
			addChip(microphoneName, microphone >= 0, EditorGlyph::Mic, EditorGlyph::MicOff, Button::Microphone, Button::MicrophoneList);

			Rect sound(x, middle - 16.0f, soundWidth, 32.0f);
			graphics.FillRoundedRectangle(hotButton == (int)Button::ComputerSound ? hot : back, sound, 6.0f);
			PaintEditorGlyph(graphics, hasComputerSound ? EditorGlyph::Volume : EditorGlyph::VolumeMute, Point(sound.x + soundWidth * 0.5f, middle), 18.0f, hasComputerSound ? light : dim);
			add(sound, Button::ComputerSound);
			x += soundWidth + 4.0f;
			Rect rate(x, middle - 16.0f, rateWidth, 32.0f);
			Color rateFill = hotButton == (int)Button::FrameRate ? hot : back;
			graphics.FillRoundedRectangle(rateFill, rate, 6.0f);
			graphics.DrawText(std::to_wstring(frameRate) + Tr(L" fps"), font, rate, light, rateFill, center);
			add(rate, Button::FrameRate);
			x += rateWidth + 8.0f;
		}

		float buttonWidth = isChoosing ? startWidth : 92.0f;
		Rect start(isChoosing ? x + 2.0f : width - 104.0f, middle - 16.0f, buttonWidth, 32.0f);
		Color fill = state == State::Finishing ? line : hotButton == (int)Button::Start ? Color::FromArgb(255, 246, 84, 90) : red;
		graphics.FillRoundedRectangle(fill, start, 6.0f);
		if (isChoosing)
			graphics.FillCircle(light, Point(start.x + 16.0f, middle), 5.0f);
		else
			graphics.FillRoundedRectangle(light, Rect(start.x + 11.0f, middle - 5.0f, 10.0f, 10.0f), 2.0f);
		graphics.DrawText(isChoosing ? startText : Tr(L"Stop"), font, Rect(start.x + 27.0f, start.y, start.width - 31.0f, start.height), light, fill);
		if (state != State::Finishing)
			add(start, Button::Start);

		if (isChoosing)
		{
			Rect close(width - 38.0f, middle - 15.0f, 30.0f, 30.0f);
			if (hotButton == (int)Button::Close)
				graphics.FillRoundedRectangle(hot, close, 6.0f);
			PaintEditorGlyph(graphics, EditorGlyph::Close, Point(close.x + 15.0f, middle), 15.0f, dim);
			add(close, Button::Close);
		}
		else
		{
			int seconds = state == State::Recording ? (int)((GetTickCount64() - stateTime) / 1000) : 0;
			wchar_t text[32] = {};
			swprintf(text, 32, L"%02d:%02d", seconds / 60, seconds % 60);
			graphics.FillCircle(state == State::Recording && seconds % 2 == 0 ? red : line, Point(40.0f, middle), 4.0f);
			graphics.DrawText(state == State::Finishing ? L"..." : text, font, Rect(50.0f, top, 50.0f, barHeight), light, back);
		}

		if (rows.empty())
			return;
		Rect list(openList == (int)Button::CameraList ? 30.0f : 30.0f + chipWidth + 8.0f, isListAbove ? 0.5f : barHeight + 5.0f, 280.0f, rows.size() * rowHeight + 8.0f);
		graphics.FillRoundedRectangle(back, list, 8.0f);
		graphics.DrawRoundedRectangle(line, list, 8.0f, 1.0f);
		for (int i = 0; i < (int)rows.size(); i++)
		{
			Rect row(list.x + 4.0f, list.y + 4.0f + i * rowHeight, list.width - 8.0f, rowHeight);
			Color rowFill = hotButton == (int)Button::Row + i ? hot : back;
			graphics.FillRoundedRectangle(rowFill, row, 5.0f);
			if (i == selectedRow)
				graphics.FillRoundedRectangle(red, Rect(row.x, row.y + 9.0f, 3.0f, rowHeight - 18.0f), 1.5f);
			graphics.DrawText(rows[(size_t)i], font, Rect(row.x + 12.0f, row.y, row.width - 20.0f, row.height), i == selectedRow ? light : dim, rowFill);
			add(row, Button::Row, i);
		}
	});
}




QuickCut::ScreenRecorderWindow::Part QuickCut::ScreenRecorderWindow::PartAt(POINT point) const
{
	int reach = (int)(10.0f * scale);
	bool isInX = point.x >= area.left - reach && point.x <= area.right + reach;
	bool isInY = point.y >= area.top - reach && point.y <= area.bottom + reach;
	if (isInX == false || isInY == false)
		return Part::New;

	bool isLeft = std::abs(point.x - area.left) <= reach;
	bool isRight = std::abs(point.x - area.right) <= reach;
	bool isTop = std::abs(point.y - area.top) <= reach;
	bool isBottom = std::abs(point.y - area.bottom) <= reach;
	if (isTop)
		return isLeft ? Part::TopLeft : isRight ? Part::TopRight : Part::Top;
	if (isBottom)
		return isLeft ? Part::BottomLeft : isRight ? Part::BottomRight : Part::Bottom;
	return isLeft ? Part::Left : isRight ? Part::Right : Part::Inside;
}

LPCWSTR QuickCut::ScreenRecorderWindow::GetCursorOf(Part part)
{
	switch (part)
	{
		case Part::Inside: return (LPCWSTR)IDC_SIZEALL;
		case Part::TopLeft:
		case Part::BottomRight: return (LPCWSTR)IDC_SIZENWSE;
		case Part::TopRight:
		case Part::BottomLeft: return (LPCWSTR)IDC_SIZENESW;
		case Part::Top:
		case Part::Bottom: return (LPCWSTR)IDC_SIZENS;
		case Part::Left:
		case Part::Right: return (LPCWSTR)IDC_SIZEWE;
		default: return (LPCWSTR)IDC_CROSS;
	}
}

void QuickCut::ScreenRecorderWindow::DragTo(POINT point)
{
	point.x = std::max(screen.left, std::min(screen.right, point.x));
	point.y = std::max(screen.top, std::min(screen.bottom, point.y));
	int moveX = point.x - dragPoint.x;
	int moveY = point.y - dragPoint.y;
	if (dragPart == Part::Inside)
	{
		area = dragArea;
		moveX = std::max((int)(screen.left - area.left), std::min((int)(screen.right - area.right), moveX));
		moveY = std::max((int)(screen.top - area.top), std::min((int)(screen.bottom - area.bottom), moveY));
		OffsetRect(&area, moveX, moveY);
	}
	else if (dragPart == Part::New)
	{
		if (std::abs(moveX) < 8 && std::abs(moveY) < 8)
			return;

		/* A new part from where the button was pressed. */
		area.left = std::min(point.x, dragPoint.x);
		area.right = std::max(point.x, dragPoint.x);
		area.top = std::min(point.y, dragPoint.y);
		area.bottom = std::max(point.y, dragPoint.y);
	}
	else
	{
		area = dragArea;
		bool isLeft = dragPart == Part::TopLeft || dragPart == Part::Left || dragPart == Part::BottomLeft;
		bool isRight = dragPart == Part::TopRight || dragPart == Part::Right || dragPart == Part::BottomRight;
		bool isTop = dragPart == Part::TopLeft || dragPart == Part::Top || dragPart == Part::TopRight;
		bool isBottom = dragPart == Part::BottomLeft || dragPart == Part::Bottom || dragPart == Part::BottomRight;
		if (isLeft)
			area.left = std::max(screen.left, std::min(area.right - smallest, area.left + moveX));
		if (isRight)
			area.right = std::min(screen.right, std::max(area.left + smallest, area.right + moveX));
		if (isTop)
			area.top = std::max(screen.top, std::min(area.bottom - smallest, area.top + moveY));
		if (isBottom)
			area.bottom = std::min(screen.bottom, std::max(area.top + smallest, area.bottom + moveY));
	}
	PaintFrame();
	PaintBar();
}

int QuickCut::ScreenRecorderWindow::ButtonAt(POINT point) const
{
	Point place(point.x / scale, point.y / scale);
	for (const Area& button : buttons)
	{
		if (button.bounds.Contains(place))
			return button.button;
	}
	return 0;
}

void QuickCut::ScreenRecorderWindow::OnButton(int button)
{
	if (button >= (int)Button::Row)
	{
		int index = button - (int)Button::Row - 1;
		std::lock_guard<std::mutex> guard(devices->lock);
		if (openList == (int)Button::CameraList && index < (int)devices->cameras.size())
			camera = index;
		if (openList == (int)Button::MicrophoneList && index < (int)devices->microphones.size())
			microphone = index;
		openList = 0;
		return;
	}

	switch ((Button)button)
	{
		case Button::Camera:
		case Button::Microphone:
		{
			/* A click turns it on and off, without a choice it's the first one. */
			std::lock_guard<std::mutex> guard(devices->lock);
			int& chosen = (Button)button == Button::Camera ? camera : microphone;
			bool hasDevice = ((Button)button == Button::Camera ? devices->cameras : devices->microphones).empty() == false;
			chosen = chosen >= 0 || hasDevice == false ? -1 : 0;
			openList = hasDevice ? 0 : (int)((Button)button == Button::Camera ? Button::CameraList : Button::MicrophoneList);
			break;
		}

		case Button::ComputerSound:
			hasComputerSound = hasComputerSound == false;
			Settings::SetNumber(L"recordComputerSound", hasComputerSound ? 1 : 0);
			break;

		case Button::FrameRate:
			frameRate = frameRate == 60 ? 30 : 60;
			Settings::SetNumber(L"recordFrameRate", frameRate);
			break;

		case Button::CameraList:
		case Button::MicrophoneList: openList = openList == button ? 0 : button; break;
		case Button::Start:
			openList = 0;
			if (state == State::Choosing)
				SetState(State::CountingDown);
			else
				StopRecording();
			break;

		case Button::Close: SetState(State::Done); break;
		default: break;
	}
}

void QuickCut::ScreenRecorderWindow::SetState(State newState)
{
	state = newState;
	stateTime = GetTickCount64();
	shownSecond = -1;
	if (state == State::CountingDown)
	{
		/* From now on the frame doesn't take the mouse any more, the program below it can be used. FFmpeg wants even sizes. */
		area.right -= (area.right - area.left) & 1;
		area.bottom -= (area.bottom - area.top) & 1;
		SetWindowLongPtrW(frame, GWL_EXSTYLE, GetWindowLongPtrW(frame, GWL_EXSTYLE) | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE);
		shownSecond = 3;
	}
	if (state == State::Done)
	{
		isFinished = true;
		return;
	}
	PaintFrame();
	PaintBar();
}

void QuickCut::ScreenRecorderWindow::StartRecording()
{
	SYSTEMTIME time = {};
	GetLocalTime(&time);
	wchar_t name[64] = {};
	swprintf(name, 64, L"\\%04d-%02d-%02d %02d-%02d-%02d", (int)time.wYear, (int)time.wMonth, (int)time.wDay, (int)time.wHour, (int)time.wMinute, (int)time.wSecond);
	std::wstring microphoneId;
	std::wstring cameraId;
	{
		std::lock_guard<std::mutex> guard(devices->lock);
		if (microphone >= 0 && microphone < (int)devices->microphones.size())
			microphoneId = devices->microphones[(size_t)microphone].id;
		if (camera >= 0 && camera < (int)devices->cameras.size())
			cameraId = devices->cameras[(size_t)camera].id;
	}
	files = { folder + name + L" " + Tr(L"Screen") + L".mp4" };
	if (cameraId.empty() == false)
		files.push_back(folder + name + L" " + Tr(L"Camera") + L".mp4");
	ScreenRecording recording;
	recording.area = area;
	recording.frameRate = frameRate;
	recording.microphone = microphoneId;
	recording.camera = cameraId;
	recording.screenFile = files.front();
	recording.cameraFile = files.back();
	if (hasComputerSound && computerSound.Start())
	{
		recording.soundPipe = computerSound.GetPipeName();
		recording.soundRate = computerSound.GetSampleRate();
	}
	isFast = isFast && ScreenRecorder::FindOutput(area, recording.output, recording.outputPlace);
	std::wstring command = ScreenRecorder::BuildCommand(recording);

	SECURITY_ATTRIBUTES security = {};
	security.nLength = sizeof(security);
	security.bInheritHandle = TRUE;
	HANDLE read = nullptr;
	STARTUPINFOW startup = {};
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESTDHANDLES;
	if (CreatePipe(&read, &input, &security, 0) != FALSE)
		SetHandleInformation(input, HANDLE_FLAG_INHERIT, 0);
	HANDLE nothing = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	startup.hStdInput = read;
	startup.hStdOutput = nothing;
	startup.hStdError = nothing;
	std::vector<wchar_t> mutableCommand(command.begin(), command.end());
	mutableCommand.push_back(L'\0');
	BOOL isStarted = CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
	if (read != nullptr)
		CloseHandle(read);
	if (nothing != INVALID_HANDLE_VALUE)
		CloseHandle(nothing);
	if (isStarted == FALSE)
	{
		process = {};
		error = Tr(L"The recording couldn't be started.");
		SetState(State::Done);
		return;
	}
	SetState(State::Recording);
}

/* FFmpeg ends the file properly when it reads a "q". */
void QuickCut::ScreenRecorderWindow::StopRecording()
{
	if (state == State::CountingDown)
	{
		SetState(State::Done);
		return;
	}
	if (state != State::Recording)
		return;

	DWORD written = 0;
	WriteFile(input, "q", 1, &written, nullptr);
	SetState(State::Finishing);
}

void QuickCut::ScreenRecorderWindow::Tick()
{
	ULONGLONG elapsed = GetTickCount64() - stateTime;
	if (state == State::Choosing && devices->isReady && hasShownDevices == false)
	{
		hasShownDevices = true;
		if (openList != 0)
			PaintBar();
	}
	else if (state == State::CountingDown)
	{
		int second = 3 - (int)(elapsed / 1000);
		if (second <= 0)
			StartRecording();
		else if (second != shownSecond)
		{
			shownSecond = second;
			PaintFrame();
		}
	}
	else if (state == State::Recording || state == State::Finishing)
	{
		bool isRunning = WaitForSingleObject(process.hProcess, 0) == WAIT_TIMEOUT;
		if (isRunning && state == State::Finishing && elapsed > 20000)
			TerminateProcess(process.hProcess, 1);
		if (isRunning == false)
		{
			for (const std::wstring& file : files)
			{
				WIN32_FILE_ATTRIBUTE_DATA data = {};
				if (GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &data) != FALSE && data.nFileSizeLow > 1024)
					results.push_back(file);
			}
			computerSound.Stop();
			if (results.empty() && isFast && state == State::Recording)
			{
				/* Not every graphics card and driver can do it. The other way works everywhere. */
				isFast = false;
				CloseHandle(process.hProcess);
				CloseHandle(process.hThread);
				CloseHandle(input);
				process = {};
				input = nullptr;
				StartRecording();
				return;
			}
			if (results.empty())
				error = Tr(L"Nothing was recorded. Another program may be using the microphone or the camera.");
			SetState(State::Done);
		}
		else if ((int)(elapsed / 1000) != shownSecond)
		{
			shownSecond = (int)(elapsed / 1000);
			PaintBar();
		}
	}
}

LRESULT CALLBACK QuickCut::ScreenRecorderWindow::StaticWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_NCCREATE)
		SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)lParam)->lpCreateParams);
	ScreenRecorderWindow* self = (ScreenRecorderWindow*)GetWindowLongPtrW(window, GWLP_USERDATA);
	return self != nullptr && self->isFinished == false ? self->WindowProc(window, message, wParam, lParam) : DefWindowProcW(window, message, wParam, lParam);
}

LRESULT QuickCut::ScreenRecorderWindow::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
	POINT place = point;
	if (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP || message == WM_MOUSEMOVE)
		ClientToScreen(window, &place);
	switch (message)
	{
		case WM_TIMER:
			Tick();
			return 0;

		case WM_MOUSEACTIVATE:
			if (window == bar)
				return MA_NOACTIVATE;
			break;

		case WM_KEYDOWN:
			if (wParam == VK_ESCAPE)
				SetState(State::Done);
			else if (wParam == VK_RETURN && state == State::Choosing)
				OnButton((int)Button::Start);
			return 0;

		case WM_SETCURSOR:
		{
			if (LOWORD(lParam) != HTCLIENT)
				break;
			POINT pointer = {};
			GetCursorPos(&pointer);
			if (window == frame)
				SetCursor(LoadCursorW(nullptr, GetCursorOf(dragPart != Part::None ? dragPart : PartAt(pointer))));
			else
				SetCursor(LoadCursorW(nullptr, hotButton == (int)Button::Grip ? (LPCWSTR)IDC_SIZEALL : (LPCWSTR)IDC_ARROW));
			return TRUE;
		}

		case WM_LBUTTONDOWN:
			if (window == frame)
			{
				if (openList != 0)
				{
					openList = 0;
					PaintBar();
				}
				dragPart = PartAt(place);
				dragPoint = place;
				dragArea = area;
				SetCapture(frame);
				return 0;
			}
			if (ButtonAt(point) == (int)Button::Grip)
			{
				isBarMoved = true;
				openList = 0;
				barGrip = { place.x - barPlace.x, place.y - barPlace.y };
				SetCapture(bar);
			}
			else
				OnButton(ButtonAt(point));
			if (isFinished == false)
				PaintBar();
			return 0;

		case WM_MOUSEMOVE:
			if (window == frame)
			{
				if (dragPart != Part::None)
					DragTo(place);
				return 0;
			}
			if (GetCapture() == bar)
			{
				barPlace = { place.x - barGrip.x, place.y - barGrip.y };
				PaintBar();
			}
			else if (ButtonAt(point) != hotButton)
			{
				hotButton = ButtonAt(point);
				TRACKMOUSEEVENT track = { sizeof(TRACKMOUSEEVENT), TME_LEAVE, bar, 0 };
				TrackMouseEvent(&track);
				PaintBar();
			}
			return 0;

		case WM_MOUSELEAVE:
			hotButton = 0;
			if (window == bar)
				PaintBar();
			return 0;

		case WM_LBUTTONUP:
			if (GetCapture() == window)
				ReleaseCapture();
			dragPart = Part::None;
			if (area.right - area.left < smallest)
				area.right = std::min(screen.right, area.left + smallest);
			if (area.bottom - area.top < smallest)
				area.bottom = std::min(screen.bottom, area.top + smallest);
			if (area.right - area.left < smallest)
				area.left = area.right - smallest;
			if (area.bottom - area.top < smallest)
				area.top = area.bottom - smallest;
			PaintFrame();
			PaintBar();
			return 0;

		case WM_CAPTURECHANGED:
			dragPart = Part::None;
			return 0;

		default:
			break;
	}
	return DefWindowProcW(window, message, wParam, lParam);
}




QuickCut::ScreenRecorder::ScreenRecorder() = default;
QuickCut::ScreenRecorder::~ScreenRecorder() = default;

bool QuickCut::ScreenRecorder::Open(HWND owner, float scale, const std::wstring& folder)
{
	if (IsOpen() || GetFfmpegPath().empty())
		return false;

	frame = std::make_unique<ScreenRecorderWindow>();
	if (frame->Open(owner, scale, folder))
		return true;
	frame.reset();
	return false;
}

/* The windows are closed here and not in one of their own messages. */
void QuickCut::ScreenRecorder::Update()
{
	if (frame == nullptr || frame->isFinished == false)
		return;

	std::vector<std::wstring> results = frame->results;
	std::wstring error = frame->error;
	frame.reset();
	if (error.empty() == false && onFailed)
		onFailed(error);
	if (results.empty() == false && onFinished)
		onFinished(results);
}

bool QuickCut::ScreenRecorder::IsOpen() const
{
	return frame != nullptr;
}

bool QuickCut::ScreenRecorder::FindOutput(const RECT& area, int& output, POINT& place)
{
	output = -1;
	IDXGIFactory1* factory = nullptr;
	IDXGIAdapter1* adapter = nullptr;
	if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&factory)))
		return false;

	if (SUCCEEDED(factory->EnumAdapters1(0, &adapter)))
	{
		IDXGIOutput* screen = nullptr;
		for (UINT i = 0; output < 0 && SUCCEEDED(adapter->EnumOutputs(i, &screen)); i++)
		{
			DXGI_OUTPUT_DESC description = {};
			screen->GetDesc(&description);
			const RECT& bounds = description.DesktopCoordinates;
			bool isUpright = description.Rotation == DXGI_MODE_ROTATION_IDENTITY || description.Rotation == DXGI_MODE_ROTATION_UNSPECIFIED;
			if (isUpright && area.left >= bounds.left && area.top >= bounds.top && area.right <= bounds.right && area.bottom <= bounds.bottom)
			{
				output = (int)i;
				place = { bounds.left, bounds.top };
			}
			screen->Release();
		}
		adapter->Release();
	}
	factory->Release();
	return output >= 0;
}

/*
	The camera gets a file of its own, so it can be put anywhere in the picture later. The microphone and the sound of the computer are mixed in
	the first track, and each of them has another one of its own behind it.
*/
std::wstring QuickCut::ScreenRecorder::BuildCommand(const ScreenRecording& recording)
{
	std::wstring width = std::to_wstring((recording.area.right - recording.area.left) & ~1);
	std::wstring height = std::to_wstring((recording.area.bottom - recording.area.top) & ~1);
	std::wstring rate = std::to_wstring(recording.frameRate);
	std::wstring command = L"\"" + GetFfmpegPath() + L"\" -hide_banner -loglevel error -y";
	if (recording.output >= 0)
	{
		command += L" -f lavfi -i \"ddagrab=output_idx=" + std::to_wstring(recording.output) + L":framerate=" + rate + L":draw_mouse=1:video_size=" + width + L"x" + height;
		command += L":offset_x=" + std::to_wstring(recording.area.left - recording.outputPlace.x) + L":offset_y=" + std::to_wstring(recording.area.top - recording.outputPlace.y) + L",hwdownload,format=bgra\"";
	}
	else
		command += L" -f gdigrab -framerate " + rate + L" -draw_mouse 1 -offset_x " + std::to_wstring(recording.area.left) + L" -offset_y " + std::to_wstring(recording.area.top) + L" -video_size " + width + L"x" + height + L" -i desktop";

	int inputs = 1;
	int soundInput = recording.soundPipe.empty() ? 0 : inputs++;
	if (soundInput > 0)
		command += L" -probesize 32 -analyzeduration 0 -f s16le -ar " + std::to_wstring(recording.soundRate) + L" -ac 2 -i \"" + recording.soundPipe + L"\"";
	int microphoneInput = recording.microphone.empty() ? 0 : inputs++;
	if (microphoneInput > 0)
		command += L" -f dshow -audio_buffer_size 50 -i \"audio=" + recording.microphone + L"\"";
	int cameraInput = recording.camera.empty() ? 0 : inputs++;
	if (cameraInput > 0)
		command += L" -rtbufsize 256M -f dshow -i \"video=" + recording.camera + L"\"";

	const std::wstring encoder = L",scale=out_color_matrix=bt709:out_range=tv,format=yuv420p -c:v libx264 -preset superfast -crf 20 -colorspace bt709 -color_primaries bt709 -color_trc bt709 -g " + std::to_wstring(recording.frameRate * 2);
	const std::wstring soundEncoder = L" -c:a aac -b:a 192k";
	bool hasBoth = soundInput > 0 && microphoneInput > 0;
	if (hasBoth)
	{
		command += L" -filter_complex \"[" + std::to_wstring(microphoneInput) + L":a]aresample=48000:async=1000,asplit[voice][voicealone];[" + std::to_wstring(soundInput) + L":a]aresample=48000:async=1000,asplit[computer][computeralone];[voice][computer]amix=inputs=2:normalize=0,alimiter=limit=0.97:level=0[both]\"";
		command += L" -map 0:v -map [both] -map [voicealone] -map [computeralone]" + soundEncoder;
		command += L" -metadata:s:a:1 title=\"" + Tr(L"Microphone") + L"\" -metadata:s:a:2 title=\"" + Tr(L"Computer") + L"\"";
	}
	else
	{
		command += L" -map 0:v";
		if (soundInput + microphoneInput > 0)
			command += L" -map " + std::to_wstring(soundInput + microphoneInput) + L":a" + soundEncoder + L" -af aresample=48000:async=1000";
	}
	command += L" -vf null" + encoder + L" -r " + rate + L" \"" + recording.screenFile + L"\"";
	if (cameraInput > 0)
		command += L" -map " + std::to_wstring(cameraInput) + L":v -vf scale=trunc(iw/2)*2:trunc(ih/2)*2" + encoder + L" -r 30 \"" + recording.cameraFile + L"\"";
	return command;
}
