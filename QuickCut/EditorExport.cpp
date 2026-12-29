#include "Editor.h"
#include "EditorParts.h"
#include "Settings.h"

#include <algorithm>






/* The export window and the one that shows how far the export is. */
namespace QuickCut
{
	using namespace LightWinUI3;
	using namespace EditorParts;

	static const wchar_t* const kExportResolutionNames[6] = { L"480P", L"720P", L"1080P", L"2K", L"4K", L"8K" };
	static const wchar_t* const kExportBitrateNames[5] = { L"Lower", L"Recommended", L"Higher", L"Custom", L"By the size of the file" };
	static const wchar_t* const kExportFormatNames[4] = { L"mp4", L"mov", L"mkv", L"webm" };
	static const wchar_t* const kExportFrameRateNames[kExportFrameRateCount] = { L"23.976fps", L"24fps", L"25fps", L"29.97fps", L"30fps", L"48fps", L"50fps", L"59.94fps", L"60fps", L"90fps", L"100fps", L"120fps", L"144fps", L"165fps", L"240fps" };
	static const wchar_t* const kExportAudioFormatNames[5] = { L"AAC", L"MP3", L"Opus", L"FLAC", L"WAV" };
	static const wchar_t* const kExportLoudnessNames[3] = { L"As it was edited", L"Even, for websites (-14 LUFS)", L"Even, for television (-23 LUFS)" };
	static const wchar_t* const kExportLightNames[3] = { L"As recorded", L"Brighter lights", L"RTX HDR (GeForce RTX)" };
	static const wchar_t* const kExportColorNames[4] = { L"Rec. 709 SDR", L"Rec. 709 SDR, 10 bit", L"HDR10 (PQ), 10 bit", L"HLG, 10 bit" };
	static const wchar_t* const kExportSubtitlesNames[3] = { L"In the picture", L"In a file of their own (SRT)", L"Both" };

	/* What the well-known places want. The shape of the picture stays the one of the project. */
	struct ExportPreset
	{
		const wchar_t* name;
		int resolution;
		int frameRate;  // Of kExportFrameRateValues, -1 = stays.
		int bitrateMode;
		int megabytes;
		MediaVideoExportCodec codec;
		MediaExportContainer container;
		MediaExportAudio audio;
		int audioBitrate;
		int loudness;
	};

	static const ExportPreset exportPresets[] =
	{
		{ L"Own settings", 2, -1, 1, 0, MediaVideoExportCodec::H264, MediaExportContainer::Mp4, MediaExportAudio::Aac, 1, 0 },
		{ L"YouTube 1080p", 2, -1, 2, 0, MediaVideoExportCodec::H264, MediaExportContainer::Mp4, MediaExportAudio::Aac, 3, 1 },
		{ L"YouTube 4K", 4, -1, 2, 0, MediaVideoExportCodec::HEVC, MediaExportContainer::Mp4, MediaExportAudio::Aac, 3, 1 },
		{ L"TikTok, Reels, Shorts", 2, 8, 1, 0, MediaVideoExportCodec::H264, MediaExportContainer::Mp4, MediaExportAudio::Aac, 1, 1 },
		{ L"Messenger, small file", 1, 4, 0, 0, MediaVideoExportCodec::H264, MediaExportContainer::Mp4, MediaExportAudio::Aac, 0, 0 },
		{ L"Discord, up to 10 MB", 1, 4, 4, 10, MediaVideoExportCodec::H264, MediaExportContainer::Mp4, MediaExportAudio::Aac, 0, 0 },
		{ L"E-mail, up to 20 MB", 1, 4, 4, 20, MediaVideoExportCodec::H264, MediaExportContainer::Mp4, MediaExportAudio::Aac, 0, 0 },
		{ L"Website (WebM)", 2, -1, 1, 0, MediaVideoExportCodec::VP9, MediaExportContainer::WebM, MediaExportAudio::Opus, 1, 0 },
		{ L"For more editing (ProRes)", 2, -1, 2, 0, MediaVideoExportCodec::ProRes, MediaExportContainer::Mov, MediaExportAudio::Wav, 3, 0 },
	};
	static constexpr int exportPresetCount = (int)(sizeof(exportPresets) / sizeof(exportPresets[0]));
	static const wchar_t* const kExportAudioBitrateNames[4] = { L"128 kbps", L"192 kbps", L"256 kbps", L"320 kbps" };
	static const wchar_t* const kExportGifResolutionNames[4] = { L"240P", L"360P", L"480P", L"720P" };
	static const wchar_t* const kExportGifFpsNames[6] = { L"10fps", L"12fps", L"15fps", L"20fps", L"24fps", L"30fps" };
	static const wchar_t* const kExportGifColorNames[3] = { L"256 colors", L"128 colors", L"64 colors" };
	static const wchar_t* const kExportGifDitherNames[3] = { L"Sierra 2-4A", L"Bayer", L"No dithering" };
	static const wchar_t* const kExportLoopNames[4] = { L"Endless", L"Once", L"3 times", L"5 times" };
	static const wchar_t* const kExportApngResolutionNames[5] = { L"240P", L"360P", L"480P", L"720P", L"1080P" };
	static const wchar_t* const kExportApngPredictionNames[6] = { L"Mixed (best compression)", L"Paeth", L"Sub", L"Up", L"Avg", L"None" };

	bool EditorExportRequest::IsOnlySound() const
	{
		return this->videoEnabled == false && this->gifEnabled == false && this->apngEnabled == false && this->audioEnabled;
	}

	void EditorExportRequest::ApplyPreset(int index)
	{
		this->presetIndex = index;
		if (index <= 0 || index >= exportPresetCount)
			return;

		const ExportPreset& preset = exportPresets[index];
		this->videoEnabled = this->audioEnabled = true;
		this->resolutionIndex = preset.resolution;
		if (preset.frameRate >= 0)
			this->frameRateIndex = preset.frameRate;
		this->bitrateMode = preset.bitrateMode;
		if (preset.megabytes > 0)
			this->wantedMegabytes = preset.megabytes;
		this->codec = preset.codec;
		this->colorIndex = 0;
		this->formatIndex = (int)preset.container;
		this->audioFormatIndex = (int)preset.audio;
		this->audioBitrateIndex = preset.audioBitrate;
		this->loudnessIndex = preset.loudness;
	}

	/* What was chosen last stays, the others follow. */
	void EditorExportRequest::FitTogether(ExportFieldId changed)
	{
		if (this->videoEnabled == false)
			return;

		MediaExportContainer container = (MediaExportContainer)this->formatIndex;
		MediaExportAudio audio = (MediaExportAudio)this->audioFormatIndex;
		bool isForWeb = this->codec == MediaVideoExportCodec::VP9 || this->codec == MediaVideoExportCodec::AV1;
		if (changed == ExportFieldId::Format)
		{
			if (container == MediaExportContainer::WebM && isForWeb == false)
				this->codec = MediaVideoExportCodec::VP9;
			else if (container != MediaExportContainer::Mov && container != MediaExportContainer::Mkv && this->codec == MediaVideoExportCodec::ProRes)
				this->codec = MediaVideoExportCodec::H264;
			else if (container == MediaExportContainer::Mov && isForWeb)
				this->codec = MediaVideoExportCodec::H264;
		}
		else if (this->codec == MediaVideoExportCodec::ProRes && container != MediaExportContainer::Mov && container != MediaExportContainer::Mkv)
			container = MediaExportContainer::Mov;
		else if ((container == MediaExportContainer::WebM && isForWeb == false) || (container == MediaExportContainer::Mov && isForWeb))
			container = MediaExportContainer::Mp4;

		if (changed == ExportFieldId::AudioFormat)
		{
			/* Everything fits into MKV. */
			bool isPossible = container == MediaExportContainer::Mkv || audio == MediaExportAudio::Aac || audio == MediaExportAudio::Mp3 || (container == MediaExportContainer::Mov && audio == MediaExportAudio::Wav);
			if (container == MediaExportContainer::WebM)
				isPossible = audio == MediaExportAudio::Opus;
			if (isPossible == false)
				container = this->codec != MediaVideoExportCodec::ProRes && audio == MediaExportAudio::Wav && isForWeb == false ? MediaExportContainer::Mov : MediaExportContainer::Mkv;
		}
		else if (container == MediaExportContainer::WebM)
			audio = MediaExportAudio::Opus;
		else if (container != MediaExportContainer::Mkv && (audio == MediaExportAudio::Opus || audio == MediaExportAudio::Flac || (audio == MediaExportAudio::Wav && container == MediaExportContainer::Mp4)))
			audio = MediaExportAudio::Aac;
		/* 10 bit needs a codec most devices can play with them. */
		if (this->colorIndex > 0 && (this->codec == MediaVideoExportCodec::H264 || this->codec == MediaVideoExportCodec::VP9))
		{
			if (changed != ExportFieldId::ColorSpace)
				this->colorIndex = 0;
			else
			{
				this->codec = container == MediaExportContainer::WebM ? MediaVideoExportCodec::AV1 : MediaVideoExportCodec::HEVC;
				if (this->codec == MediaVideoExportCodec::HEVC && container == MediaExportContainer::WebM)
					container = MediaExportContainer::Mp4;
			}
		}
		if (this->codec == MediaVideoExportCodec::ProRes && this->bitrateMode > 2)
			this->bitrateMode = 1;
		this->formatIndex = (int)container;
		this->audioFormatIndex = (int)audio;
	}

	/* The names in front of the numbers let other versions of the program read it too. */
	std::wstring EditorExportRequest::ToText() const
	{
		std::wstring text;
		auto add = [&text](const wchar_t* name, int value) { text += std::wstring(name) + L"=" + std::to_wstring(value) + L";"; };
		add(L"preset", this->presetIndex);
		add(L"video", this->videoEnabled);
		add(L"sound", this->audioEnabled);
		add(L"resolution", this->resolutionIndex);
		add(L"quality", this->bitrateMode);
		add(L"kbps", this->customBitrateKbps);
		add(L"kbpsMax", this->customBitrateMaxKbps);
		add(L"cbr", this->customRateControl == 0);
		add(L"megabytes", this->wantedMegabytes);
		add(L"codec", (int)this->codec);
		add(L"format", this->formatIndex);
		add(L"fps", (int)std::lround(kExportFrameRateValues[this->frameRateIndex] * 1000.0));
		add(L"soundFormat", this->audioFormatIndex);
		add(L"soundQuality", this->audioBitrateIndex);
		add(L"loudness", this->loudnessIndex);
		add(L"colors", this->colorIndex);
		add(L"lights", this->lightsIndex);
		add(L"subtitles", this->subtitlesIndex);
		return text;
	}

	void EditorExportRequest::FromText(const std::wstring& text)
	{
		auto read = [&text](const wchar_t* name, int fallback, int highest)
		{
			std::wstring key = std::wstring(name) + L"=";
			size_t start = text.compare(0, key.size(), key) == 0 ? 0 : text.find(L";" + key);
			if (start == std::wstring::npos)
				return fallback;
			int value = _wtoi(text.c_str() + start + key.size() + (start > 0 ? 1 : 0));
			return value >= 0 && value <= highest ? value : fallback;
		};
		this->presetIndex = read(L"preset", 0, exportPresetCount - 1);
		this->videoEnabled = read(L"video", 1, 1) != 0;
		this->audioEnabled = read(L"sound", 1, 1) != 0;
		this->resolutionIndex = read(L"resolution", 2, 5);
		this->bitrateMode = read(L"quality", 1, 4);
		this->customBitrateKbps = read(L"kbps", 12000, 500000);
		this->customBitrateMaxKbps = read(L"kbpsMax", 0, 500000);
		this->customRateControl = read(L"cbr", 0, 1) != 0 ? 0 : 1;
		if (this->bitrateMode == 3 && this->customRateControl == 1 && this->customBitrateMaxKbps <= this->customBitrateKbps)
			this->customBitrateMaxKbps = std::min(500000, std::max(this->customBitrateKbps + 1000, this->customBitrateKbps * 3 / 2));
		this->wantedMegabytes = std::max(1, read(L"megabytes", 25, 100000));
		this->codec = (MediaVideoExportCodec)read(L"codec", 0, (int)MediaVideoExportCodec::ProRes);
		this->formatIndex = read(L"format", 0, (int)MediaExportContainer::WebM);
		int rate = read(L"fps", 60000, 1000000);
		for (int i = 0; i < kExportFrameRateCount; i++)
		{
			if (std::fabs(kExportFrameRateValues[i] * 1000.0 - rate) < 1.0)
				this->frameRateIndex = i;
		}
		this->audioFormatIndex = read(L"soundFormat", 0, (int)MediaExportAudio::Wav);
		this->audioBitrateIndex = read(L"soundQuality", 1, 3);
		this->loudnessIndex = read(L"loudness", 0, 2);
		this->colorIndex = read(L"colors", 0, (int)MediaExportColor::Count - 1);
		this->lightsIndex = read(L"lights", 0, (int)HdrLights::Count - 1);
		this->subtitlesIndex = read(L"subtitles", 0, 2);
		this->FitTogether(ExportFieldId::Codec);
	}

	static std::wstring FormatExportSizeMB(double megabytes)
	{
		wchar_t buffer[64] = {};
		if (megabytes < 10.0)
			swprintf_s(buffer, Tr(L"%.1f MB").c_str(), std::max(0.0, megabytes));
		else
			swprintf_s(buffer, Tr(L"%.0f MB").c_str(), megabytes);
		return buffer;
	}

	static std::wstring GetExportFormatText(const EditorExportRequest& request)
	{
		std::wstring text;
		auto append = [&text](const std::wstring& part)
		{
			if (text.empty() == false)
				text += L" + ";
			text += part;
		};
		if (request.videoEnabled)
			append(kExportFormatNames[request.formatIndex]);
		if (request.IsOnlySound())
			append(GetMediaExportExtension((MediaExportAudio)request.audioFormatIndex).substr(1));
		if (request.gifEnabled)
			append(L"gif");
		if (request.apngEnabled)
			append(L"apng");
		return text.empty() ? L"—" : text;
	}

	static std::wstring GetExportCodecText(const EditorExportRequest& request)
	{
		std::wstring text;
		auto append = [&text](const std::wstring& part)
		{
			if (text.empty() == false)
				text += L" + ";
			text += part;
		};
		if (request.videoEnabled)
		{
			std::wstring codec = kExportCodecNames[(int)request.codec];
			codec += L" · " + GetMediaHardwareEncoderActiveLabel(request.encoder, request.codec);
			append(codec);
		}
		if (request.IsOnlySound())
			append(kExportAudioFormatNames[request.audioFormatIndex]);
		if (request.gifEnabled)
			append(L"GIF");
		if (request.apngEnabled)
			append(L"APNG");
		return text.empty() ? L"—" : text;
	}

	static std::wstring GetExportResolutionText(const EditorExportRequest& request, double aspect)
	{
		int width = 0;
		int height = 0;
		if (request.videoEnabled)
		{
			int index = std::max(0, std::min(5, request.resolutionIndex));
			ComputeExportDimensions(aspect, kExportResolutionSides[index], width, height);
			return std::to_wstring(width) + L"×" + std::to_wstring(height) + L" (" + kExportResolutionNames[index] + L")";
		}
		if (request.gifEnabled)
		{
			int index = std::max(0, std::min(3, request.gifResolutionIndex));
			ComputeExportDimensions(aspect, kExportGifResolutionSides[index], width, height);
			return L"GIF " + std::to_wstring(width) + L"×" + std::to_wstring(height);
		}
		if (request.apngEnabled)
		{
			int index = std::max(0, std::min(4, request.apngResolutionIndex));
			ComputeExportDimensions(aspect, kExportApngResolutionSides[index], width, height);
			return L"APNG " + std::to_wstring(width) + L"×" + std::to_wstring(height);
		}
		return L"\u2014";
	}

	static std::wstring GetExportBitrateText(const EditorExportRequest& request)
	{
		if (request.videoEnabled == false)
			return L"—";
		if (request.bitrateMode == 4)
			return std::to_wstring(request.wantedMegabytes) + L" MB";
		if (request.bitrateMode == 3)
		{
			int low = std::max(100, std::min(500000, request.customBitrateKbps));
			int high = std::max(0, std::min(500000, request.customBitrateMaxKbps));
			if (request.customRateControl == 1 && high > low)
				return std::to_wstring(low) + L"–" + std::to_wstring(high) + Tr(L" kbps (") + L"VBR)";
			return std::to_wstring(low) + Tr(L" kbps (") + (request.customRateControl == 0 ? L"CBR" : L"VBR") + L")";
		}
		int index = std::max(0, std::min(2, request.bitrateMode));
		return Tr(kExportBitrateNames[index]);
	}

	static std::wstring GetExportFrameRateText(const EditorExportRequest& request)
	{
		int index = std::max(0, std::min(kExportFrameRateCount - 1, request.frameRateIndex));
		std::wstring text = kExportFrameRateNames[index];
		if (text.size() > 3 && text.compare(text.size() - 3, 3, L"fps") == 0)
			text = text.substr(0, text.size() - 3) + Tr(L" fps");
		return text;
	}

	static std::wstring GetExportFieldLabel(ExportFieldId field)
	{
		switch (field)
		{
			case ExportFieldId::Preset: return Tr(L"Preset");
			case ExportFieldId::Resolution: return Tr(L"Resolution");
			case ExportFieldId::Bitrate: return Tr(L"Bitrate");
			case ExportFieldId::Codec: return Tr(L"Codec");
			case ExportFieldId::Format: return Tr(L"Format");
			case ExportFieldId::FrameRate: return Tr(L"Frame rate");
			case ExportFieldId::AudioFormat: return Tr(L"Format");
			case ExportFieldId::AudioBitrate: return Tr(L"Bitrate");
			case ExportFieldId::Loudness: return Tr(L"Loudness");
			case ExportFieldId::ColorSpace: return Tr(L"Color space");
			case ExportFieldId::Lights: return Tr(L"Lights in HDR");
			case ExportFieldId::Subtitles: return Tr(L"Subtitles");
			case ExportFieldId::GifResolution: return Tr(L"Resolution");
			case ExportFieldId::GifFps: return Tr(L"Frame rate");
			case ExportFieldId::GifColors: return Tr(L"Colors");
			case ExportFieldId::GifDither: return Tr(L"Dithering");
			case ExportFieldId::GifLoop: return Tr(L"Loop");
			case ExportFieldId::ApngResolution: return Tr(L"Resolution");
			case ExportFieldId::ApngFps: return Tr(L"Frame rate");
			case ExportFieldId::ApngLoop: return Tr(L"Loop");
			case ExportFieldId::ApngPrediction: return Tr(L"Prediction");
			default: return L"";
		}
	}

	EditorExportPopup::EditorExportPopup(const EditorExportRequest& initial, double aspectRatio, double durationSeconds, const std::wstring& projectName, const MediaDecodedFrame& previewFrame)
	{
		navigatesParts = true;
		this->isModal = true; // The rest of the program waits until it's answered.
		this->focusable = true; // Tab comes back from the boxes to the rows.
		this->request = initial;
		this->aspectRatio = std::max(0.2, std::min(5.0, aspectRatio));
		this->durationSeconds = std::max(0.0, durationSeconds);
		this->projectName = projectName.empty() ? L"QuickCut" : projectName;
		this->accessibleName = Tr(L"Export") + L" \u2014 " + this->projectName;
		this->request.name = SanitizeExportBaseName(this->request.name.empty() ? this->projectName : this->request.name);
		if (this->request.directory.empty())
			this->request.directory = GetDefaultExportDirectory();
		this->request.resolutionIndex = std::max(0, std::min(5, this->request.resolutionIndex));
		this->request.bitrateMode = std::max(0, std::min(4, this->request.bitrateMode));
		this->request.durationSeconds = this->durationSeconds;
		this->request.customBitrateKbps = std::max(100, std::min(500000, this->request.customBitrateKbps));
		this->request.customBitrateMaxKbps = std::max(0, std::min(500000, this->request.customBitrateMaxKbps));
		this->request.customRateControl = std::max(0, std::min(1, this->request.customRateControl));
		if (this->request.bitrateMode == 3 && this->request.customRateControl == 1 && this->request.customBitrateMaxKbps <= this->request.customBitrateKbps)
			this->request.customBitrateMaxKbps = std::min(500000, std::max(this->request.customBitrateKbps + 1000, this->request.customBitrateKbps * 3 / 2));
		this->request.formatIndex = std::max(0, std::min(3, this->request.formatIndex));
		this->request.frameRateIndex = std::max(0, std::min(kExportFrameRateCount - 1, this->request.frameRateIndex));
		this->request.audioFormatIndex = std::max(0, std::min(4, this->request.audioFormatIndex));
		this->request.audioBitrateIndex = std::max(0, std::min(3, this->request.audioBitrateIndex));
		this->request.gifResolutionIndex = std::max(0, std::min(3, this->request.gifResolutionIndex));
		this->request.gifFrameRateIndex = std::max(0, std::min(5, this->request.gifFrameRateIndex));
		this->request.gifColorsIndex = std::max(0, std::min(2, this->request.gifColorsIndex));
		this->request.gifDitherIndex = std::max(0, std::min(2, this->request.gifDitherIndex));
		this->request.gifLoopIndex = std::max(0, std::min(3, this->request.gifLoopIndex));
		this->request.apngResolutionIndex = std::max(0, std::min(4, this->request.apngResolutionIndex));
		this->request.apngFrameRateIndex = std::max(0, std::min(5, this->request.apngFrameRateIndex));
		this->request.apngLoopIndex = std::max(0, std::min(3, this->request.apngLoopIndex));
		this->request.apngPredictionIndex = std::max(0, std::min(5, this->request.apngPredictionIndex));

		this->shadowMargin = 12.0f;
		this->padding = 20.0f;
		this->cornerRadius = 8.0f;
		this->surfaceColor = this->GetPalette().flyoutBackground;
		this->bounds.width = this->contentWidth + this->shadowMargin * 2.0f;
		this->bounds.height = this->GetInnerTop() + this->headerHeight + this->bodyHeight + this->footerHeight + this->padding + this->shadowMargin;

		auto preview = std::make_unique<PictureBox>();
		preview->scaling = ImageScaling::Contain;
		preview->backgroundColor = Color::FromArgb(255, 14, 17, 22);
		if (previewFrame.width > 0 && previewFrame.height > 0 && previewFrame.pixels.empty() == false)
			preview->LoadFromPixels(previewFrame.width, previewFrame.height, previewFrame.pixels);
		this->previewPicture = this->Add(std::move(preview));

		auto name = std::make_unique<TextBox>();
		name->SetText(this->request.name);
		name->placeholder = Tr(L"Video name");
		this->nameBox = this->Add(std::move(name));

		auto path = std::make_unique<TextBox>();
		path->SetText(this->request.directory);
		path->placeholder = Tr(L"Export folder");
		this->pathBox = this->Add(std::move(path));

		auto bitrate = std::make_unique<TextBox>();
		bitrate->placeholder = L"12000";
		bitrate->maxLength = 7;
		this->customBitrateBox = this->Add(std::move(bitrate));
		this->customBitrateBox->onTextChanged = [this]()
		{
			int value = _wtoi(this->customBitrateBox->GetText().c_str());
			if (this->request.bitrateMode == 4)
				this->request.wantedMegabytes = std::max(1, std::min(100000, value));
			else if (value >= 100)
				this->request.customBitrateKbps = std::min(500000, value);
			this->Invalidate();
		};

		auto bitrateMax = std::make_unique<TextBox>();
		bitrateMax->placeholder = L"24000";
		bitrateMax->maxLength = 7;
		this->customBitrateMaxBox = this->Add(std::move(bitrateMax));
		this->customBitrateMaxBox->onTextChanged = [this]()
		{
			int value = _wtoi(this->customBitrateMaxBox->GetText().c_str());
			if (value >= 100)
				this->request.customBitrateMaxKbps = std::min(500000, value);
			this->Invalidate();
		};
		this->UpdateBitrateBox();

		this->UpdateChildBounds();
	}

	float EditorExportPopup::GetInnerLeft() const
	{
		return this->shadowMargin + this->padding;
	}

	float EditorExportPopup::GetInnerTop() const
	{
		return this->shadowMargin + this->padding;
	}

	float EditorExportPopup::GetPreviewWidth() const
	{
		return 300.0f - std::max(0.0f, 752.0f - this->contentWidth) * 0.7f; // The form needs its room in a narrow window.
	}

	float EditorExportPopup::GetPreviewHeight() const
	{
		return std::round(this->GetPreviewWidth() * 17.0f / 30.0f);
	}

	float EditorExportPopup::GetFormLeft() const
	{
		return this->GetInnerLeft() + this->GetPreviewWidth() + 20.0f;
	}

	float EditorExportPopup::GetFormWidth() const
	{
		return this->contentWidth - this->padding * 2.0f - this->GetPreviewWidth() - 20.0f;
	}

	Rect EditorExportPopup::GetHeaderBounds() const
	{
		return Rect(this->GetInnerLeft(), this->GetInnerTop(), this->contentWidth - this->padding * 2.0f, this->headerHeight);
	}

	Rect EditorExportPopup::GetPreviewBounds() const
	{
		return Rect(this->GetInnerLeft(), this->GetInnerTop() + this->headerHeight, this->GetPreviewWidth(), this->GetPreviewHeight());
	}

	Rect EditorExportPopup::GetFormBounds() const
	{
		return Rect(this->GetFormLeft(), this->GetInnerTop() + this->headerHeight, this->GetFormWidth(), this->bodyHeight);
	}

	Rect EditorExportPopup::GetFooterBounds() const
	{
		return Rect(this->GetInnerLeft(), this->GetInnerTop() + this->headerHeight + this->bodyHeight, this->contentWidth - this->padding * 2.0f, this->footerHeight);
	}

	Rect EditorExportPopup::GetExportButtonBounds() const
	{
		Rect footer = this->GetFooterBounds();
		return Rect(footer.Right() - 112.0f, footer.y + 10.0f, 112.0f, 32.0f);
	}

	Rect EditorExportPopup::GetCancelButtonBounds() const
	{
		Rect exportBounds = this->GetExportButtonBounds();
		return Rect(exportBounds.x - 8.0f - 96.0f, exportBounds.y, 96.0f, 32.0f);
	}

	Rect EditorExportPopup::GetQueueButtonBounds() const
	{
		Rect cancelBounds = this->GetCancelButtonBounds();
		float width = std::ceil(Graphics::MeasureText(Tr(L"Add to the queue"), Typography::GetFont(TextStyle::Caption)).width) + 26.0f;
		return Rect(cancelBounds.x - 8.0f - width, cancelBounds.y, width, 32.0f);
	}

	float EditorExportPopup::GetScrollMax() const
	{
		ExportLayout layout;
		this->BuildLayout(layout);
		return std::max(0.0f, layout.contentHeight - this->bodyHeight);
	}

	void EditorExportPopup::ClampScroll()
	{
		this->scrollOffset = std::max(0.0f, std::min(this->scrollOffset, this->GetScrollMax()));
	}

	void EditorExportPopup::BuildLayout(ExportLayout& layout) const
	{
		layout = ExportLayout();
		float formLeft = this->GetFormLeft();
		float formTop = this->GetInnerTop() + this->headerHeight;
		layout.preview = this->GetPreviewBounds();
		layout.form = Rect(formLeft, formTop, this->GetFormWidth() + 8.0f, this->bodyHeight); // The scroll bar runs beside the rows.
		float formWidth = this->GetFormWidth() - 4.0f;
		layout.footer = this->GetFooterBounds();
		layout.exportButton = this->GetExportButtonBounds();
		layout.cancelButton = this->GetCancelButtonBounds();

		const float labelWidth = 150.0f;
		const float controlX = formLeft + labelWidth;
		const float controlWidth = std::max(60.0f, formWidth - labelWidth);
		float y = formTop - this->scrollOffset;

		layout.nameRow = Rect(controlX, y + 3.0f, controlWidth, 28.0f);
		y += 36.0f;
		const float browseWidth = 32.0f;
		layout.pathRow = Rect(controlX, y + 3.0f, controlWidth - browseWidth - 4.0f, 28.0f);
		layout.pathBrowse = Rect(controlX + controlWidth - browseWidth, y + 3.0f, browseWidth, 28.0f);
		y += 36.0f;

		auto addField = [&](ExportFieldId field, bool enabled)
		{
			layout.rows.push_back({ field, Rect(formLeft, y, formWidth, 34.0f), Rect(controlX, y + 3.0f, controlWidth, 28.0f), true, enabled });
			y += 34.0f;
		};

		addField(ExportFieldId::Preset, true);
		y += 8.0f;
		layout.videoHeader = Rect(formLeft, y, formWidth, 32.0f);
		layout.videoCheck = Rect(formLeft + 4.0f, y + 7.0f, 18.0f, 18.0f);
		y += 32.0f;
		if (this->videoExpanded)
		{
			bool enabled = this->request.videoEnabled;
			addField(ExportFieldId::Resolution, enabled);
			addField(ExportFieldId::Bitrate, enabled);
			if (this->request.bitrateMode >= 3)
			{
				layout.customBitrateRow = Rect(controlX, y + 3.0f, 120.0f, 28.0f);
				layout.customBitrateBox = layout.customBitrateRow;
				y += 34.0f;
			}
			if (this->request.bitrateMode == 3)
			{
				if (this->request.customRateControl == 1)
				{
					layout.customBitrateMaxRow = Rect(controlX, y + 3.0f, 120.0f, 28.0f);
					layout.customBitrateMaxBox = layout.customBitrateMaxRow;
					y += 34.0f;
				}
				layout.customCbr = Rect(controlX, y + 2.0f, controlWidth, 24.0f);
				y += 26.0f;
				layout.customVbr = Rect(controlX, y + 2.0f, controlWidth, 24.0f);
				y += 26.0f;
			}
			addField(ExportFieldId::Codec, enabled);
			addField(ExportFieldId::Format, enabled);
			addField(ExportFieldId::FrameRate, enabled);
			addField(ExportFieldId::Subtitles, enabled);
			addField(ExportFieldId::ColorSpace, enabled);
			if (this->request.colorIndex >= (int)MediaExportColor::Hdr10)
				addField(ExportFieldId::Lights, enabled);
		}
		y += 8.0f;

		layout.audioHeader = Rect(formLeft, y, formWidth, 32.0f);
		layout.audioCheck = Rect(formLeft + 4.0f, y + 7.0f, 18.0f, 18.0f);
		y += 32.0f;
		if (this->audioExpanded)
		{
			bool enabled = this->request.audioEnabled;
			addField(ExportFieldId::AudioFormat, enabled);
			addField(ExportFieldId::AudioBitrate, this->IsFieldEnabled(ExportFieldId::AudioBitrate));
			addField(ExportFieldId::Loudness, enabled);
		}
		y += 8.0f;

		layout.gifHeader = Rect(formLeft, y, formWidth, 32.0f);
		layout.gifCheck = Rect(formLeft + 4.0f, y + 7.0f, 18.0f, 18.0f);
		y += 32.0f;
		if (this->gifExpanded)
		{
			bool enabled = this->request.gifEnabled;
			addField(ExportFieldId::GifResolution, enabled);
			addField(ExportFieldId::GifFps, enabled);
			addField(ExportFieldId::GifColors, enabled);
			addField(ExportFieldId::GifDither, enabled);
			addField(ExportFieldId::GifLoop, enabled);
		}
		y += 8.0f;

		layout.apngHeader = Rect(formLeft, y, formWidth, 32.0f);
		layout.apngCheck = Rect(formLeft + 4.0f, y + 7.0f, 18.0f, 18.0f);
		y += 32.0f;
		if (this->apngExpanded)
		{
			bool enabled = this->request.apngEnabled;
			addField(ExportFieldId::ApngResolution, enabled);
			addField(ExportFieldId::ApngFps, enabled);
			addField(ExportFieldId::ApngLoop, enabled);
			addField(ExportFieldId::ApngPrediction, enabled);
		}
		y += 12.0f;
		layout.contentHeight = (y + this->scrollOffset) - formTop;
	}

	/* The player found a newer picture after the window was opened. */
	void EditorExportPopup::SetPicture(int width, int height, const std::vector<BYTE>& pixels)
	{
		this->previewPicture->LoadFromPixels(width, height, pixels);
	}

	void EditorExportPopup::UpdateChildBounds()
	{
		ExportLayout layout;
		this->BuildLayout(layout);
		this->contentHeight = layout.contentHeight;
		this->previewPicture->SetBounds(layout.preview);

		float formTop = layout.form.y;
		float formBottom = layout.form.Bottom();
		auto isVisible = [formTop, formBottom](const Rect& rect)
		{
			return rect.height > 0.0f && rect.y >= formTop - 0.5f && rect.Bottom() <= formBottom + 0.5f;
		};

		bool nameVisible = isVisible(layout.nameRow);
		this->nameBox->visible = nameVisible;
		if (nameVisible)
			this->nameBox->SetBounds(layout.nameRow);

		bool pathVisible = isVisible(layout.pathRow);
		this->pathBox->visible = pathVisible;
		if (pathVisible)
			this->pathBox->SetBounds(layout.pathRow);

		bool customVisible = this->openField == ExportFieldId::None && isVisible(layout.customBitrateBox);
		this->customBitrateBox->visible = customVisible;
		if (customVisible)
			this->customBitrateBox->SetBounds(layout.customBitrateBox);

		bool customMaxVisible = this->openField == ExportFieldId::None && isVisible(layout.customBitrateMaxBox);
		this->customBitrateMaxBox->visible = customMaxVisible;
		if (customMaxVisible)
			this->customBitrateMaxBox->SetBounds(layout.customBitrateMaxBox);
	}

	bool EditorExportPopup::IsSectionEnabled(ExportSectionId section) const
	{
		switch (section)
		{
			case ExportSectionId::Video: return this->request.videoEnabled;
			case ExportSectionId::Audio: return this->request.audioEnabled;
			case ExportSectionId::Gif: return this->request.gifEnabled;
			default: return this->request.apngEnabled;
		}
	}

	bool EditorExportPopup::IsSectionExpanded(ExportSectionId section) const
	{
		switch (section)
		{
			case ExportSectionId::Video: return this->videoExpanded;
			case ExportSectionId::Audio: return this->audioExpanded;
			case ExportSectionId::Gif: return this->gifExpanded;
			default: return this->apngExpanded;
		}
	}

	void EditorExportPopup::ToggleSection(ExportSectionId section, bool checkboxClicked)
	{
		auto toggle = [checkboxClicked](bool& enabled, bool& expanded)
		{
			if (checkboxClicked)
			{
				enabled = !enabled;
				expanded = enabled;
			}
			else
			{
				expanded = !expanded;
			}
		};

		switch (section)
		{
			case ExportSectionId::Video: toggle(this->request.videoEnabled, this->videoExpanded); break;
			case ExportSectionId::Audio: toggle(this->request.audioEnabled, this->audioExpanded); break;
			case ExportSectionId::Gif: toggle(this->request.gifEnabled, this->gifExpanded); break;
			default: toggle(this->request.apngEnabled, this->apngExpanded); break;
		}
		this->request.FitTogether(ExportFieldId::Codec);

		this->openField = ExportFieldId::None;
		this->ClampScroll();
		this->UpdateChildBounds();
		this->Invalidate();
	}

	std::vector<std::wstring> EditorExportPopup::GetFieldOptions(ExportFieldId field) const
	{
		auto translate = [](const wchar_t* const* names, int count)
		{
			std::vector<std::wstring> texts;
			for (int i = 0; i < count; i++)
				texts.push_back(Tr(names[i]));
			return texts;
		};

		switch (field)
		{
			case ExportFieldId::Preset:
			{
				std::vector<std::wstring> names;
				for (const ExportPreset& preset : exportPresets)
					names.push_back(Tr(preset.name));
				return names;
			}

			case ExportFieldId::Resolution: return translate(kExportResolutionNames, 6);
			case ExportFieldId::Bitrate: return translate(kExportBitrateNames, this->request.codec == MediaVideoExportCodec::ProRes ? 3 : 5);
			case ExportFieldId::Codec: return translate(kExportCodecNames, 5);
			case ExportFieldId::Format: return translate(kExportFormatNames, 4);
			case ExportFieldId::FrameRate: return translate(kExportFrameRateNames, kExportFrameRateCount);
			case ExportFieldId::Loudness: return translate(kExportLoudnessNames, 3);
			case ExportFieldId::ColorSpace: return translate(kExportColorNames, 4);
			case ExportFieldId::Lights: return translate(kExportLightNames, 3);
			case ExportFieldId::Subtitles: return translate(kExportSubtitlesNames, 3);
			case ExportFieldId::AudioFormat: return translate(kExportAudioFormatNames, 5);
			case ExportFieldId::AudioBitrate: return translate(kExportAudioBitrateNames, 4);
			case ExportFieldId::GifResolution: return translate(kExportGifResolutionNames, 4);
			case ExportFieldId::GifFps: return translate(kExportGifFpsNames, 6);
			case ExportFieldId::GifColors: return translate(kExportGifColorNames, 3);
			case ExportFieldId::GifDither: return translate(kExportGifDitherNames, 3);
			case ExportFieldId::GifLoop: return translate(kExportLoopNames, 4);
			case ExportFieldId::ApngResolution: return translate(kExportApngResolutionNames, 5);
			case ExportFieldId::ApngFps: return translate(kExportGifFpsNames, 6);
			case ExportFieldId::ApngLoop: return translate(kExportLoopNames, 4);
			case ExportFieldId::ApngPrediction: return translate(kExportApngPredictionNames, 6);
			default: return {};
		}
	}

	int EditorExportPopup::GetFieldSelectedIndex(ExportFieldId field) const
	{
		switch (field)
		{
			case ExportFieldId::Resolution: return this->request.resolutionIndex;
			case ExportFieldId::Bitrate: return this->request.bitrateMode;
			case ExportFieldId::Preset: return this->request.presetIndex;
			case ExportFieldId::Codec: return (int)this->request.codec;
			case ExportFieldId::Loudness: return this->request.loudnessIndex;
			case ExportFieldId::ColorSpace: return this->request.colorIndex;
			case ExportFieldId::Lights: return this->request.lightsIndex;
			case ExportFieldId::Subtitles: return this->request.subtitlesIndex;
			case ExportFieldId::Format: return this->request.formatIndex;
			case ExportFieldId::FrameRate: return this->request.frameRateIndex;
			case ExportFieldId::AudioFormat: return this->request.audioFormatIndex;
			case ExportFieldId::AudioBitrate: return this->request.audioBitrateIndex;
			case ExportFieldId::GifResolution: return this->request.gifResolutionIndex;
			case ExportFieldId::GifFps: return this->request.gifFrameRateIndex;
			case ExportFieldId::GifColors: return this->request.gifColorsIndex;
			case ExportFieldId::GifDither: return this->request.gifDitherIndex;
			case ExportFieldId::GifLoop: return this->request.gifLoopIndex;
			case ExportFieldId::ApngResolution: return this->request.apngResolutionIndex;
			case ExportFieldId::ApngFps: return this->request.apngFrameRateIndex;
			case ExportFieldId::ApngLoop: return this->request.apngLoopIndex;
			case ExportFieldId::ApngPrediction: return this->request.apngPredictionIndex;
			default: return 0;
		}
	}

	void EditorExportPopup::SetFieldSelectedIndex(ExportFieldId field, int index)
	{
		int count = (int)this->GetFieldOptions(field).size();
		if (count <= 0)
			return;
		index = std::max(0, std::min(count - 1, index));
		switch (field)
		{
			case ExportFieldId::Resolution: this->request.resolutionIndex = index; break;
			case ExportFieldId::Bitrate:
				this->request.bitrateMode = index;
				if (index == 3 && this->request.customRateControl == 1 && this->request.customBitrateMaxKbps <= this->request.customBitrateKbps)
					this->request.customBitrateMaxKbps = std::min(500000, std::max(this->request.customBitrateKbps + 1000, this->request.customBitrateKbps * 3 / 2));
				break;
			case ExportFieldId::Preset: this->request.ApplyPreset(index); break;
			case ExportFieldId::Codec: this->request.codec = (MediaVideoExportCodec)index; break;
			case ExportFieldId::Loudness: this->request.loudnessIndex = index; break;
			case ExportFieldId::ColorSpace: this->request.colorIndex = index; break;
			case ExportFieldId::Lights: this->request.lightsIndex = index; break;
			case ExportFieldId::Subtitles: this->request.subtitlesIndex = index; break;
			case ExportFieldId::Format: this->request.formatIndex = index; break;
			case ExportFieldId::FrameRate: this->request.frameRateIndex = index; break;
			case ExportFieldId::AudioFormat: this->request.audioFormatIndex = index; break;
			case ExportFieldId::AudioBitrate: this->request.audioBitrateIndex = index; break;
			case ExportFieldId::GifResolution: this->request.gifResolutionIndex = index; break;
			case ExportFieldId::GifFps: this->request.gifFrameRateIndex = index; break;
			case ExportFieldId::GifColors: this->request.gifColorsIndex = index; break;
			case ExportFieldId::GifDither: this->request.gifDitherIndex = index; break;
			case ExportFieldId::GifLoop: this->request.gifLoopIndex = index; break;
			case ExportFieldId::ApngResolution: this->request.apngResolutionIndex = index; break;
			case ExportFieldId::ApngFps: this->request.apngFrameRateIndex = index; break;
			case ExportFieldId::ApngLoop: this->request.apngLoopIndex = index; break;
			case ExportFieldId::ApngPrediction: this->request.apngPredictionIndex = index; break;
			default: break;
		}

		/* A preset with something else in it is the user's own. */
		bool isOfPreset = field == ExportFieldId::Preset || field == ExportFieldId::Subtitles || field >= ExportFieldId::GifResolution;
		if (isOfPreset == false)
			this->request.presetIndex = 0;
		this->request.FitTogether(field);
		this->UpdateBitrateBox();
	}

	std::wstring EditorExportPopup::GetFieldValueText(ExportFieldId field) const
	{
		std::vector<std::wstring> options = this->GetFieldOptions(field);
		int index = this->GetFieldSelectedIndex(field);
		if (index < 0 || index >= (int)options.size())
			return L"";
		return options[(size_t)index];
	}

	bool EditorExportPopup::IsFieldEnabled(ExportFieldId field) const
	{
		switch (field)
		{
			case ExportFieldId::Resolution:
			case ExportFieldId::Bitrate:
			case ExportFieldId::Codec:
			case ExportFieldId::Format:
			case ExportFieldId::FrameRate:
			case ExportFieldId::ColorSpace:
			case ExportFieldId::Lights:
			case ExportFieldId::Subtitles: return this->request.videoEnabled;
			case ExportFieldId::Preset: return true;
			case ExportFieldId::AudioFormat:
			case ExportFieldId::Loudness: return this->request.audioEnabled;
			case ExportFieldId::AudioBitrate: return this->request.audioEnabled && this->request.audioFormatIndex < (int)MediaExportAudio::Flac;
			case ExportFieldId::GifResolution:
			case ExportFieldId::GifFps:
			case ExportFieldId::GifColors:
			case ExportFieldId::GifDither:
			case ExportFieldId::GifLoop: return this->request.gifEnabled;
			case ExportFieldId::ApngResolution:
			case ExportFieldId::ApngFps:
			case ExportFieldId::ApngLoop:
			case ExportFieldId::ApngPrediction: return this->request.apngEnabled;
			default: return false;
		}
	}

	Rect EditorExportPopup::GetDropdownBounds(const ExportLayout& layout) const
	{
		if (this->openField == ExportFieldId::None)
			return Rect();
		for (const ExportRowLayout& row : layout.rows)
		{
			if (row.field != this->openField)
				continue;
			int count = (int)this->GetFieldOptions(this->openField).size();
			float height = (float)count * 30.0f + 8.0f;
			float x = row.control.x;
			float width = row.control.width;
			float y = row.control.y + row.control.height + 2.0f;
			float topLimit = std::max(layout.form.y, layout.pathRow.Bottom()) + 4.0f; // The boxes of the name and the folder are above everything that's painted here.
			float bottomLimit = layout.form.y + layout.form.height - 4.0f;

			/* A list that's too long can be moved with the wheel. */
			int most = std::max(1, (int)((bottomLimit - topLimit - 8.0f) / 30.0f));
			height = (float)std::min(count, most) * 30.0f + 8.0f;
			if (y + height > bottomLimit)
				y = row.control.y - height - 2.0f;
			y = std::max(topLimit, std::min(y, bottomLimit - height));
			return Rect(x, y, width, height);
		}
		return Rect();
	}

	int EditorExportPopup::GetShownOptionCount(const Rect& menu) const
	{
		return (int)std::lround((menu.height - 8.0f) / 30.0f);
	}

	int EditorExportPopup::HitTestDropdown(Point point, const ExportLayout& layout) const
	{
		if (this->openField == ExportFieldId::None)
			return -1;
		Rect menu = this->GetDropdownBounds(layout);
		if (menu.width <= 1.0f || menu.Contains(point) == false)
			return -1;
		for (int i = 0; i < this->GetShownOptionCount(menu); i++)
		{
			Rect option(menu.x + 4.0f, menu.y + 4.0f + (float)i * 30.0f, menu.width - 8.0f, 30.0f);
			if (option.Contains(point))
				return this->firstOption + i;
		}
		return -1;
	}

	int EditorExportPopup::HitTest(Point point, const ExportLayout& layout) const
	{
		if (layout.exportButton.Contains(point))
			return 1;
		if (this->GetQueueButtonBounds().Contains(point))
			return 4;
		if (layout.cancelButton.Contains(point))
			return 2;
		if (layout.form.Contains(point) == false)
			return 0;
		if (layout.pathBrowse.Contains(point) || layout.pathRow.Contains(point))
			return 3;
		if (layout.videoCheck.Contains(point))
			return 10;
		if (layout.videoHeader.Contains(point))
			return 11;
		if (layout.audioCheck.Contains(point))
			return 12;
		if (layout.audioHeader.Contains(point))
			return 13;
		if (layout.gifCheck.Contains(point))
			return 14;
		if (layout.gifHeader.Contains(point))
			return 15;
		if (layout.apngCheck.Contains(point))
			return 16;
		if (layout.apngHeader.Contains(point))
			return 17;
		if (this->request.videoEnabled && this->videoExpanded && this->request.bitrateMode == 3)
		{
			if (layout.customCbr.Contains(point))
				return 18;
			if (layout.customVbr.Contains(point))
				return 19;
		}
		for (const ExportRowLayout& row : layout.rows)
		{
			if (row.field != ExportFieldId::None && row.dropdown && row.enabled && row.bounds.Contains(point))
				return 100 + (int)row.field;
		}
		return 0;
	}

	void EditorExportPopup::Activate(int id)
	{
		switch (id)
		{
			case 1: this->TriggerExport(); return;
			case 2: if (this->window != nullptr) this->window->ClosePopup(); return;
			case 4: this->TriggerExport(true); return;
			case 3: this->BrowseDirectory(); return;
			case 10: this->ToggleSection(ExportSectionId::Video, true); return;
			case 11: this->ToggleSection(ExportSectionId::Video, false); return;
			case 12: this->ToggleSection(ExportSectionId::Audio, true); return;
			case 13: this->ToggleSection(ExportSectionId::Audio, false); return;
			case 14: this->ToggleSection(ExportSectionId::Gif, true); return;
			case 15: this->ToggleSection(ExportSectionId::Gif, false); return;
			case 16: this->ToggleSection(ExportSectionId::Apng, true); return;
			case 17: this->ToggleSection(ExportSectionId::Apng, false); return;
			case 18:
				this->request.customRateControl = 0;
				this->UpdateBitrateBox();
				this->ClampScroll();
				this->UpdateChildBounds();
				this->Invalidate();
				return;
			case 19:
				this->request.customRateControl = 1;
				if (this->request.customBitrateMaxKbps <= this->request.customBitrateKbps)
					this->request.customBitrateMaxKbps = std::min(500000, std::max(this->request.customBitrateKbps + 1000, this->request.customBitrateKbps * 3 / 2));
				this->UpdateBitrateBox();
				this->ClampScroll();
				this->UpdateChildBounds();
				this->Invalidate();
				return;
			default: break;
		}

		if (id >= 100 && id < 200)
		{
			ExportFieldId field = (ExportFieldId)(id - 100);
			if (this->IsFieldEnabled(field))
			{
				this->openField = field;

				/* The chosen one is in the middle of a list that doesn't fit. */
				ExportLayout opened;
				this->BuildLayout(opened);
				int shown = this->GetShownOptionCount(this->GetDropdownBounds(opened));
				int count = (int)this->GetFieldOptions(field).size();
				this->firstOption = std::max(0, std::min(count - shown, this->GetFieldSelectedIndex(field) - shown / 2));
				this->UpdateChildBounds();
				this->Invalidate();
			}
		}
	}

	void EditorExportPopup::UpdateBitrateBox()
	{
		std::wstring text = std::to_wstring(this->request.bitrateMode == 4 ? this->request.wantedMegabytes : this->request.customBitrateKbps);
		if (this->customBitrateBox->GetText() != text)
			this->customBitrateBox->SetText(text);
		std::wstring maxText = std::to_wstring(this->request.customBitrateMaxKbps);
		if (this->customBitrateMaxBox != nullptr && this->customBitrateMaxBox->GetText() != maxText)
			this->customBitrateMaxBox->SetText(maxText);
	}

	void EditorExportPopup::ChooseOption(int index)
	{
		if (this->openField == ExportFieldId::None)
			return;
		ExportFieldId field = this->openField;
		this->SetFieldSelectedIndex(field, index);
		this->openField = ExportFieldId::None;
		this->ClampScroll();
		this->UpdateChildBounds();
		this->Invalidate();
	}

	void EditorExportPopup::BrowseDirectory()
	{
		std::wstring folder = ChooseFolder(this->window != nullptr ? this->window->GetHandle() : nullptr, Tr(L"Choose a folder for the export"), this->pathBox->GetText());
		if (folder.empty() == false)
		{
			this->request.directory = folder;
			this->pathBox->SetText(folder);
		}
		this->Invalidate();
	}

	void EditorExportPopup::TriggerExport(bool isQueued)
	{
		if (this->request.videoEnabled == false && this->request.gifEnabled == false && this->request.apngEnabled == false && this->request.audioEnabled == false)
			return;

		EditorExportRequest result = this->request;
		if (result.bitrateMode == 3)
		{
			int low = std::max(100, std::min(500000, result.customBitrateKbps));
			int high = std::max(0, std::min(500000, result.customBitrateMaxKbps));
			if (result.customRateControl == 1)
			{
				if (high < low)
					std::swap(low, high);
				if (high <= low)
					high = std::min(500000, low + 1000);
				result.customBitrateKbps = low;
				result.customBitrateMaxKbps = high;
			}
			else
			{
				result.customBitrateKbps = low;
				result.customBitrateMaxKbps = 0;
			}
		}
		if (this->nameBox != nullptr)
			result.name = SanitizeExportBaseName(this->nameBox->GetText());
		if (this->pathBox != nullptr)
		{
			std::wstring directory = this->pathBox->GetText();
			size_t first = directory.find_first_not_of(L" \t\r\n");
			size_t last = directory.find_last_not_of(L" \t\r\n");
			directory = first == std::wstring::npos ? L"" : directory.substr(first, last - first + 1);
			if (directory.empty() == false)
				result.directory = directory;
		}
		std::function<void(const EditorExportRequest&)> callback = isQueued ? this->onQueued : this->onExport;
		if (this->window != nullptr)
			this->window->ClosePopup();
		if (callback)
			callback(result);
	}

	std::wstring EditorExportPopup::GetSummaryText() const
	{
		EditorExportRequest current = this->request;
		if (this->nameBox != nullptr)
			current.name = SanitizeExportBaseName(this->nameBox->GetText());
		double sizeMB = EstimateExportSizeMB(current, this->aspectRatio, this->durationSeconds);
		return Tr(L"Duration: ") + GetMediaDurationLabel(this->durationSeconds) + Tr(L"  |  Size: about ") + FormatExportSizeMB(sizeMB);
	}

	/* In the middle of the window. In a low one the form gets shorter and scrolls, the buttons are always there. */
	void EditorExportPopup::FitInto(Size client)
	{
		const float margin = 8.0f;
		this->contentWidth = std::max(600.0f, std::min(752.0f, client.width - margin * 2.0f));
		float fixedHeight = this->headerHeight + this->footerHeight + this->padding * 2.0f;
		this->bodyHeight = std::max(120.0f, std::min(540.0f, client.height - margin * 2.0f - fixedHeight));
		float height = this->bodyHeight + fixedHeight;
		float x = std::max(margin, std::round((client.width - this->contentWidth) * 0.5f));
		float y = std::max(margin, std::round((client.height - height) * 0.5f));
		this->SetBounds(x - this->shadowMargin, y - this->shadowMargin, this->contentWidth + this->shadowMargin * 2.0f, height + this->shadowMargin * 2.0f);

		this->openField = ExportFieldId::None;
		this->ClampScroll();
		this->UpdateChildBounds();
	}

	void EditorExportPopup::Show(Window* window)
	{
		std::unique_ptr<Control> self(this);
		if (window == nullptr)
			return;

		this->FitInto(window->GetLogicalSize());
		window->OpenPopup(std::move(self), Point(this->bounds.x, this->bounds.y));
	}

	void EditorExportPopup::OnPaint(Graphics& graphics)
	{
		Popup::OnPaint(graphics);
		const Palette& palette = this->GetPalette();
		Color base = this->GetBackgroundColor();
		ExportLayout layout;
		this->BuildLayout(layout);

		Font titleFont = Typography::GetFont(TextStyle::Subtitle);
		Font bodyFont = Typography::GetFont(TextStyle::Body);
		Font strongFont = Typography::GetFont(TextStyle::BodyStrong);
		Font captionFont = Typography::GetFont(TextStyle::Caption);
		TextFormat left;
		left.vertical = VerticalAlignment::Center;
		left.singleLine = true;
		left.ellipsis = true;
		TextFormat centered = left;
		centered.horizontal = TextHorizontalAlignment::Center;

		Rect header = this->GetHeaderBounds();
		graphics.DrawText(Tr(L"Export \u2014 ") + this->projectName, titleFont, header, Rendering::Compose(palette.textPrimary, base), base, left);

		/* Frame behind the preview picture, which is painted by the child PictureBox on top. */
		Rect previewFrame(layout.preview.x - 2.0f, layout.preview.y - 2.0f, layout.preview.width + 4.0f, layout.preview.height + 4.0f);
		graphics.FillRoundedRectangle(Rendering::Compose(palette.solidBackgroundTertiary, base), previewFrame, 6.0f);
		graphics.DrawRoundedRectangle(Rendering::Compose(palette.dividerStroke, base), previewFrame, 6.0f, 1.0f);

		graphics.PushClip(layout.form);

		const float labelWidth = 150.0f;
		graphics.DrawText(Tr(L"File name"), bodyFont, Rect(layout.form.x, layout.nameRow.y - 3.0f, labelWidth, 34.0f), Rendering::Compose(palette.textPrimary, base), base, left);
		graphics.DrawText(Tr(L"Folder"), bodyFont, Rect(layout.form.x, layout.pathRow.y - 3.0f, labelWidth, 34.0f), Rendering::Compose(palette.textPrimary, base), base, left);

		bool browseHot = this->hotId == 3 || this->pressedId == 3;
		Color browseFill = Rendering::Compose(this->pressedId == 3 ? palette.controlFillTertiary : (browseHot ? palette.controlFillSecondary : palette.controlFillDefault), base);
		graphics.FillRoundedRectangle(browseFill, layout.pathBrowse, 4.0f);
		graphics.DrawRoundedRectangle(Rendering::Compose(palette.controlStrokeDefault, base), layout.pathBrowse, 4.0f, 1.0f);
		graphics.DrawText(L"…", strongFont, layout.pathBrowse, Rendering::Compose(palette.textPrimary, browseFill), base, centered);

		auto drawSection = [&](const Rect& headerRect, const Rect& checkRect, const std::wstring& title, bool enabled, bool expanded, int checkId, int headerId)
		{
			if (this->hotId == checkId || this->hotId == headerId)
				graphics.FillRoundedRectangle(Rendering::Compose(palette.subtleFillSecondary, base), headerRect, 5.0f);

			Color checkColor = Rendering::Compose(enabled ? palette.accentDefault : palette.controlStrokeDefault, base);
			if (enabled)
				graphics.FillRoundedRectangle(Rendering::Compose(palette.accentDefault, base), checkRect, 4.0f);
			graphics.DrawRoundedRectangle(checkColor, checkRect, 4.0f, 1.2f);
			if (enabled)
				Rendering::DrawCheckMark(graphics, Rect(checkRect.x + 3.0f, checkRect.y + 3.0f, 12.0f, 12.0f), Rendering::Compose(palette.textOnAccentPrimary, base), 1.6f);

			graphics.DrawText(title, strongFont, Rect(headerRect.x + 30.0f, headerRect.y, headerRect.width - 60.0f, headerRect.height), Rendering::Compose(palette.textPrimary, base), base, left);
			float ax = headerRect.Right() - 18.0f;
			float ay = headerRect.y + headerRect.height * 0.5f;
			Color arrowColor = Rendering::Compose(palette.textSecondary, base);
			if (expanded)
				graphics.DrawLines(arrowColor, { Point(ax - 5.0f, ay + 2.0f), Point(ax, ay - 3.0f), Point(ax + 5.0f, ay + 2.0f) }, 1.4f, true);
			else
				graphics.DrawLines(arrowColor, { Point(ax - 5.0f, ay - 2.0f), Point(ax, ay + 3.0f), Point(ax + 5.0f, ay - 2.0f) }, 1.4f, true);
		};

		drawSection(layout.videoHeader, layout.videoCheck, Tr(L"Video"), this->request.videoEnabled, this->videoExpanded, 10, 11);
		drawSection(layout.audioHeader, layout.audioCheck, this->request.IsOnlySound() ? Tr(L"Only the sound, as a file of its own") : Tr(L"Audio"), this->request.audioEnabled, this->audioExpanded, 12, 13);
		drawSection(layout.gifHeader, layout.gifCheck, Tr(L"Export a GIF"), this->request.gifEnabled, this->gifExpanded, 14, 15);
		drawSection(layout.apngHeader, layout.apngCheck, Tr(L"Export an APNG"), this->request.apngEnabled, this->apngExpanded, 16, 17);

		for (const ExportRowLayout& row : layout.rows)
		{
			if (row.bounds.Bottom() < layout.form.y || row.bounds.y > layout.form.Bottom())
				continue;
			Color labelColor = Rendering::Compose(row.enabled ? palette.textPrimary : palette.textDisabled, base);
			graphics.DrawText(GetExportFieldLabel(row.field), bodyFont, Rect(row.bounds.x, row.bounds.y, labelWidth, row.bounds.height), labelColor, base, left);

			int fieldId = 100 + (int)row.field;
			bool hot = row.enabled && (this->hotId == fieldId || this->openField == row.field);
			bool pressed = row.enabled && this->pressedId == fieldId;
			Color fill = row.enabled ? (pressed ? palette.controlFillTertiary : (hot ? palette.controlFillSecondary : palette.controlFillDefault)) : palette.controlFillDisabled;
			Color fillComposed = Rendering::Compose(fill, base);
			graphics.FillRoundedRectangle(fillComposed, row.control, 4.0f);
			graphics.DrawRoundedRectangle(Rendering::Compose(row.enabled ? palette.controlStrokeDefault : palette.dividerStroke, base), row.control, 4.0f, 1.0f);
			graphics.DrawText(this->GetFieldValueText(row.field), bodyFont, Rect(row.control.x + 10.0f, row.control.y, row.control.width - 36.0f, row.control.height), Rendering::Compose(row.enabled ? palette.textPrimary : palette.textDisabled, fillComposed), base, left);
			float cx = row.control.Right() - 16.0f;
			float cy = row.control.y + row.control.height * 0.5f;
			graphics.DrawLines(Rendering::Compose(row.enabled ? palette.textSecondary : palette.textDisabled, base), { Point(cx - 4.5f, cy - 2.0f), Point(cx, cy + 2.5f), Point(cx + 4.5f, cy - 2.0f) }, 1.3f, true);
		}

		if (this->videoExpanded && this->request.bitrateMode == 4)
		{
			graphics.DrawText(Tr(L"Not larger than"), bodyFont, Rect(layout.form.x, layout.customBitrateRow.y - 3.0f, labelWidth, 34.0f), Rendering::Compose(palette.textPrimary, base), base, left);
			graphics.DrawText(L"MB", bodyFont, Rect(layout.customBitrateRow.Right() + 8.0f, layout.customBitrateRow.y, 60.0f, 28.0f), Rendering::Compose(palette.textSecondary, base), base, left);
		}
		if (this->request.videoEnabled && this->videoExpanded && this->request.bitrateMode == 3)
		{
			bool isRange = this->request.customRateControl == 1;
			graphics.DrawText(isRange ? Tr(L"From, kbps") : Tr(L"Bitrate, kbps"), bodyFont, Rect(layout.form.x, layout.customBitrateRow.y - 3.0f, labelWidth, 34.0f), Rendering::Compose(palette.textPrimary, base), base, left);
			graphics.DrawText(L"Kbps", bodyFont, Rect(layout.customBitrateRow.Right() + 8.0f, layout.customBitrateRow.y, 60.0f, 28.0f), Rendering::Compose(palette.textSecondary, base), base, left);
			if (isRange)
			{
				graphics.DrawText(Tr(L"To, kbps"), bodyFont, Rect(layout.form.x, layout.customBitrateMaxRow.y - 3.0f, labelWidth, 34.0f), Rendering::Compose(palette.textPrimary, base), base, left);
				graphics.DrawText(L"Kbps", bodyFont, Rect(layout.customBitrateMaxRow.Right() + 8.0f, layout.customBitrateMaxRow.y, 60.0f, 28.0f), Rendering::Compose(palette.textSecondary, base), base, left);
			}

			auto drawRadio = [&](const Rect& rect, bool selected, const std::wstring& label, int id)
			{
				if (this->hotId == id)
					graphics.FillRoundedRectangle(Rendering::Compose(palette.subtleFillSecondary, base), rect, 4.0f);
				Point center(rect.x + 9.0f, rect.y + rect.height * 0.5f);
				graphics.DrawCircle(Rendering::Compose(selected ? palette.accentDefault : palette.textSecondary, base), center, 7.0f, 1.3f);
				if (selected)
					graphics.FillCircle(Rendering::Compose(palette.accentDefault, base), center, 3.6f);
				graphics.DrawText(label, captionFont, Rect(rect.x + 24.0f, rect.y, rect.width - 24.0f, rect.height), Rendering::Compose(palette.textPrimary, base), base, left);
			};
			drawRadio(layout.customCbr, this->request.customRateControl == 0, Tr(L"Fixed bitrate"), 18);
			drawRadio(layout.customVbr, this->request.customRateControl == 1, Tr(L"Range from and to"), 19);
		}

		if (layout.contentHeight > this->bodyHeight + 0.5f)
		{
			float trackX = layout.form.Right() - 5.0f;
			float trackY = layout.form.y + 4.0f;
			float trackH = layout.form.height - 8.0f;
			graphics.FillRoundedRectangle(Rendering::Compose(palette.subtleFillSecondary, base), Rect(trackX, trackY, 3.0f, trackH), 1.5f);
			float thumbH = std::max(26.0f, trackH * (this->bodyHeight / layout.contentHeight));
			float maxScroll = std::max(0.01f, layout.contentHeight - this->bodyHeight);
			float thumbY = trackY + (trackH - thumbH) * (this->scrollOffset / maxScroll);
			graphics.FillRoundedRectangle(Rendering::Compose(palette.textSecondary, base), Rect(trackX, thumbY, 3.0f, thumbH), 1.5f);
		}

		graphics.PopClip();

		graphics.FillRectangle(Rendering::Compose(palette.dividerStroke, base), Rect(layout.footer.x, layout.footer.y, layout.footer.width, 1.0f));
		graphics.DrawText(this->GetSummaryText(), captionFont, Rect(layout.footer.x, layout.footer.y + 10.0f, layout.footer.width - 232.0f, layout.footer.height - 10.0f), Rendering::Compose(palette.textSecondary, base), base, left);

		Color cancelFill = Rendering::Compose(this->pressedId == 2 ? palette.controlFillTertiary : (this->hotId == 2 ? palette.controlFillSecondary : palette.controlFillDefault), base);
		graphics.FillRoundedRectangle(cancelFill, layout.cancelButton, Rendering::controlCornerRadius);
		Rendering::DrawElevationBorder(graphics, layout.cancelButton, Rendering::controlCornerRadius, palette.controlStrokeDefault, palette.controlStrokeSecondary, 1.0f);
		graphics.DrawText(Tr(L"Cancel"), captionFont, layout.cancelButton, Rendering::Compose(palette.textPrimary, cancelFill), base, centered);
		Rect queueButton = this->GetQueueButtonBounds();
		Color queueFill = Rendering::Compose(this->pressedId == 4 && this->hotId == 4 ? palette.controlFillTertiary : this->hotId == 4 ? palette.controlFillSecondary : palette.controlFillDefault, base);
		graphics.FillRoundedRectangle(queueFill, queueButton, Rendering::controlCornerRadius);
		Rendering::DrawElevationBorder(graphics, queueButton, Rendering::controlCornerRadius, palette.controlStrokeDefault, palette.controlStrokeSecondary, 1.0f);
		graphics.DrawText(Tr(L"Add to the queue"), captionFont, queueButton, Rendering::Compose(palette.textPrimary, queueFill), base, centered);

		bool anyOutput = this->request.videoEnabled || this->request.gifEnabled || this->request.apngEnabled || this->request.audioEnabled;
		Color exportFill = Rendering::Compose(anyOutput == false ? palette.accentDisabled : (this->pressedId == 1 ? palette.accentTertiary : (this->hotId == 1 ? palette.accentSecondary : palette.accentDefault)), base);
		graphics.FillRoundedRectangle(exportFill, layout.exportButton, Rendering::controlCornerRadius);
		Rendering::DrawElevationBorder(graphics, layout.exportButton, Rendering::controlCornerRadius, palette.controlStrokeOnAccentDefault, palette.controlStrokeOnAccentSecondary, 1.0f);
		graphics.DrawText(Tr(L"Export"), captionFont, layout.exportButton, Rendering::Compose(anyOutput ? palette.textOnAccentPrimary : palette.textOnAccentDisabled, exportFill), base, centered);

		if (this->openField != ExportFieldId::None)
		{
			Rect menu = this->GetDropdownBounds(layout);
			if (menu.width > 1.0f)
			{
				graphics.FillRoundedRectangle(Rendering::Compose(palette.solidBackgroundSecondary, base), menu, 6.0f);
				graphics.DrawRoundedRectangle(Rendering::Compose(palette.dividerStroke, base), menu, 6.0f, 1.0f);
				std::vector<std::wstring> options = this->GetFieldOptions(this->openField);
				int selected = this->GetFieldSelectedIndex(this->openField);
				int shown = this->GetShownOptionCount(menu);
				if (shown < (int)options.size())
				{
					float track = menu.height - 12.0f;
					Rect thumb(menu.Right() - 6.0f, menu.y + 6.0f + track * this->firstOption / options.size(), 3.0f, track * shown / options.size());
					graphics.FillRoundedRectangle(Rendering::Compose(palette.textTertiary, base), thumb, 1.5f);
				}
				for (int i = this->firstOption; i < std::min((int)options.size(), this->firstOption + shown); i++)
				{
					Rect option(menu.x + 4.0f, menu.y + 4.0f + (float)(i - this->firstOption) * 30.0f, menu.width - 8.0f, 30.0f);
					int optionId = 200 + i;
					if (this->hotId == optionId)
						graphics.FillRoundedRectangle(Rendering::Compose(palette.subtleFillSecondary, base), option, 4.0f);
					if (i == selected)
						Rendering::DrawCheckMark(graphics, Rect(option.x + 8.0f, option.y + 8.0f, 14.0f, 14.0f), Rendering::Compose(palette.accentDefault, base), 1.7f);
					graphics.DrawText(options[(size_t)i], bodyFont, Rect(option.x + 30.0f, option.y, option.width - 36.0f, option.height), Rendering::Compose(palette.textPrimary, base), base, left);
				}
			}
		}
	}

	void EditorExportPopup::OnMouseMove(const MouseEventArgs& e)
	{
		ExportLayout layout;
		this->BuildLayout(layout);
		int id = 0;
		if (this->openField != ExportFieldId::None)
		{
			int option = this->HitTestDropdown(e.location, layout);
			if (option >= 0)
				id = 200 + option;
		}
		if (id == 0)
			id = this->HitTest(e.location, layout);
		if (id != this->hotId)
		{
			this->hotId = id;
			this->Invalidate();
		}
	}

	void EditorExportPopup::OnMouseLeave()
	{
		if (this->hotId != 0)
		{
			this->hotId = 0;
			this->Invalidate();
		}
	}

	bool EditorExportPopup::OnMouseDown(const MouseEventArgs& e)
	{
		if (e.button != 1)
			return false;

		ExportLayout layout;
		this->BuildLayout(layout);
		if (this->openField != ExportFieldId::None)
		{
			int option = this->HitTestDropdown(e.location, layout);
			if (option >= 0)
			{
				this->hotId = 200 + option;
				this->pressedId = 200 + option;
				this->Invalidate();
				return true;
			}
			this->openField = ExportFieldId::None;
			this->UpdateChildBounds();
			this->Invalidate();
		}

		int id = this->HitTest(e.location, layout);
		if (id == 0)
			return false;
		this->hotId = id;
		this->pressedId = id;
		this->Invalidate();
		return true;
	}

	void EditorExportPopup::OnMouseUp(const MouseEventArgs& e)
	{
		int pressed = this->pressedId;
		this->pressedId = 0;
		if (pressed == 0)
		{
			this->Invalidate();
			return;
		}

		if (pressed >= 200)
		{
			ExportLayout layout;
			this->BuildLayout(layout);
			int option = this->HitTestDropdown(e.location, layout);
			if (option == pressed - 200)
				this->ChooseOption(option);
			else
				this->Invalidate();
			return;
		}

		ExportLayout layout;
		this->BuildLayout(layout);
		if (this->HitTest(e.location, layout) == pressed)
			this->Activate(pressed);
		else
			this->Invalidate();
	}

	bool EditorExportPopup::OnMouseWheel(const MouseEventArgs& e)
	{
		if (this->openField != ExportFieldId::None)
		{
			ExportLayout layout;
			this->BuildLayout(layout);
			Rect menu = this->GetDropdownBounds(layout);
			int most = (int)this->GetFieldOptions(this->openField).size() - this->GetShownOptionCount(menu);
			if (most > 0 && menu.Contains(e.location))
			{
				this->firstOption = std::max(0, std::min(most, this->firstOption - e.wheelDelta / 40));
				this->hotId = 200 + this->HitTestDropdown(e.location, layout);
				this->Invalidate();
				return true;
			}
			this->openField = ExportFieldId::None;
			this->UpdateChildBounds();
		}
		this->scrollOffset -= (float)e.wheelDelta / 120.0f * 48.0f;
		this->ClampScroll();
		this->UpdateChildBounds();
		this->Invalidate();
		return true;
	}




	EditorExportProgressPopup::EditorExportProgressPopup(const EditorExportRequest& request, double aspectRatio, double durationSeconds, const MediaDecodedFrame& previewFrame, const std::wstring& projectName)
	{
		navigatesParts = true;
		this->focusable = true;
		this->isModal = true; // Nothing behind it can be used, and it only ends with Cancel or Close.
		this->blocksEscape = true; // Escape doesn't cancel a running export, the Cancel button does.
		this->request = request;
		this->projectName = projectName.empty() ? L"QuickCut" : projectName;
		this->accessibleName = Tr(L"Export") + L" \u2014 " + this->projectName;
		this->durationSeconds = std::max(0.0, durationSeconds);
		this->request.name = SanitizeExportBaseName(this->request.name.empty() ? this->projectName : this->request.name);
		this->shadowMargin = 12.0f;
		this->padding = 20.0f;
		this->cornerRadius = 8.0f;
		this->surfaceColor = this->GetPalette().flyoutBackground;

		if (this->request.videoEnabled)
		{
			int index = std::max(0, std::min(5, this->request.resolutionIndex));
			ComputeExportDimensions(aspectRatio, kExportResolutionSides[index], this->videoWidth, this->videoHeight);
			this->videoBitrateKbps = GetExportVideoBitrateKbps(this->request, this->videoWidth, this->videoHeight);
		}
		else
		{
			int index = std::max(0, std::min(4, this->request.apngResolutionIndex));
			ComputeExportDimensions(aspectRatio, this->request.gifEnabled ? kExportGifResolutionSides[std::max(0, std::min(3, this->request.gifResolutionIndex))] : kExportApngResolutionSides[index], this->videoWidth, this->videoHeight);
			this->videoBitrateKbps = 0;
		}

		this->estimatedSizeMB = EstimateExportSizeMB(this->request, aspectRatio, this->durationSeconds);
		this->codecText = GetExportCodecText(this->request);
		this->formatText = GetExportFormatText(this->request);
		this->resolutionText = GetExportResolutionText(this->request, aspectRatio);
		this->bitrateText = GetExportBitrateText(this->request);
		this->frameRateText = GetExportFrameRateText(this->request);

		auto preview = std::make_unique<PictureBox>();
		preview->scaling = ImageScaling::Contain;
		preview->backgroundColor = Color::FromArgb(255, 14, 17, 22);
		if (previewFrame.width > 0 && previewFrame.height > 0 && previewFrame.pixels.empty() == false)
			preview->LoadFromPixels(previewFrame.width, previewFrame.height, previewFrame.pixels);
		this->previewPicture = this->Add(std::move(preview));

		this->UpdateSize();
		this->previewPicture->SetBounds(this->GetPreviewBounds());
	}

	float EditorExportProgressPopup::GetInnerLeft() const
	{
		return this->shadowMargin + this->padding;
	}

	float EditorExportProgressPopup::GetInnerTop() const
	{
		return this->shadowMargin + this->padding;
	}

	Rect EditorExportProgressPopup::GetHeaderBounds() const
	{
		return Rect(this->GetInnerLeft(), this->GetInnerTop(), this->contentWidth - this->padding * 2.0f, this->headerHeight);
	}

	Rect EditorExportProgressPopup::GetPreviewBounds() const
	{
		return Rect(this->GetInnerLeft(), this->GetInnerTop() + this->headerHeight, this->contentWidth < 752.0f ? 270.0f : 300.0f, this->contentWidth < 752.0f ? 153.0f : 170.0f);
	}

	Rect EditorExportProgressPopup::GetSummaryBounds() const
	{
		return Rect(this->GetPreviewBounds().Right() + 16.0f, this->GetInnerTop() + this->headerHeight, this->contentWidth - this->padding * 2.0f - this->GetPreviewBounds().width - 16.0f, 260.0f);
	}

	Rect EditorExportProgressPopup::GetProgressBarBounds() const
	{
		float footerTop = this->GetInnerTop() + this->headerHeight + this->bodyHeight;
		return Rect(this->GetInnerLeft(), footerTop + 30.0f, this->contentWidth - this->padding * 2.0f, 12.0f);
	}

	Rect EditorExportProgressPopup::GetDoneButtonBounds() const
	{
		float footerTop = this->GetInnerTop() + this->headerHeight + this->bodyHeight;
		float right = this->GetInnerLeft() + this->contentWidth - this->padding * 2.0f;
		return Rect(right - 120.0f, footerTop + 54.0f, 120.0f, 32.0f);
	}

	Rect EditorExportProgressPopup::GetCancelButtonBounds() const
	{
		Rect done = this->GetDoneButtonBounds();
		return Rect(this->succeeded ? done.x - 8.0f - 100.0f : done.Right() - 100.0f, done.y, 100.0f, 32.0f);
	}

	void EditorExportProgressPopup::UpdateSize()
	{
		this->bounds.width = this->contentWidth + this->shadowMargin * 2.0f;
		this->bounds.height = this->GetInnerTop() + this->headerHeight + this->bodyHeight + this->footerHeight + this->padding + this->shadowMargin;
	}

	void EditorExportProgressPopup::SetState(const std::wstring& statusText, float progress, bool finished, bool succeeded)
	{
		this->statusText = statusText;
		this->progress = std::max(0.0f, std::min(1.0f, progress));
		bool isNew = finished && this->finished == false;
		this->finished = finished;
		this->succeeded = succeeded;
		this->blocksEscape = finished == false; // While it runs only the Cancel button stops it; when it's over Escape closes the window.
		if (isNew)
			Accessibility::Announce(this->window, statusText);
	}

	void EditorExportProgressPopup::SetFileSize(double megabytes)
	{
		this->estimatedSizeMB = megabytes;
		this->isSizeKnown = true;
	}

	/* A newer picture of what the export is drawing right now. */
	void EditorExportProgressPopup::SetPicture(int width, int height, const std::vector<BYTE>& pixels)
	{
		if (this->previewPicture == nullptr || width <= 0 || height <= 0 || pixels.empty())
			return;
		this->previewPicture->LoadFromPixels(width, height, pixels);
	}

	void EditorExportProgressPopup::FitInto(Size client)
	{
		const float margin = 8.0f;
		this->contentWidth = std::max(600.0f, std::min(752.0f, client.width - margin * 2.0f));
		float height = this->bounds.height - this->shadowMargin * 2.0f;
		float x = std::max(margin, std::round((client.width - this->contentWidth) * 0.5f));
		float y = std::max(margin, std::round((client.height - height) * 0.5f));
		this->SetBounds(x - this->shadowMargin, y - this->shadowMargin, this->contentWidth + this->shadowMargin * 2.0f, this->bounds.height);
		this->previewPicture->SetBounds(this->GetPreviewBounds());
	}

	void EditorExportProgressPopup::Show(Window* window)
	{
		std::unique_ptr<Control> self(this);
		if (window == nullptr)
			return;

		this->FitInto(window->GetLogicalSize());
		window->OpenPopup(std::move(self), Point(this->bounds.x, this->bounds.y));
	}

	void EditorExportProgressPopup::OnPaint(Graphics& graphics)
	{
		Popup::OnPaint(graphics);
		const Palette& palette = this->GetPalette();
		Color base = this->GetBackgroundColor();
		Font titleFont = Typography::GetFont(TextStyle::Subtitle);
		Font bodyFont = Typography::GetFont(TextStyle::Body);
		Font strongFont = Typography::GetFont(TextStyle::BodyStrong);
		Font captionFont = Typography::GetFont(TextStyle::Caption);
		TextFormat left;
		left.vertical = VerticalAlignment::Center;
		left.singleLine = true;
		left.ellipsis = true;
		TextFormat right = left;
		right.horizontal = TextHorizontalAlignment::Right;
		TextFormat centered = left;
		centered.horizontal = TextHorizontalAlignment::Center;

		Rect header = this->GetHeaderBounds();
		graphics.DrawText(Tr(L"Export \u2014 ") + this->projectName, titleFont, header, Rendering::Compose(palette.textPrimary, base), base, left);

		Rect previewFrame(this->GetPreviewBounds().x - 2.0f, this->GetPreviewBounds().y - 2.0f, this->GetPreviewBounds().width + 4.0f, this->GetPreviewBounds().height + 4.0f);
		graphics.FillRoundedRectangle(Rendering::Compose(palette.solidBackgroundTertiary, base), previewFrame, 6.0f);
		graphics.DrawRoundedRectangle(Rendering::Compose(palette.dividerStroke, base), previewFrame, 6.0f, 1.0f);

		Rect summary = this->GetSummaryBounds();
		graphics.FillRoundedRectangle(Rendering::Compose(palette.solidBackgroundTertiary, base), summary, 6.0f);
		graphics.DrawRoundedRectangle(Rendering::Compose(palette.dividerStroke, base), summary, 6.0f, 1.0f);
		graphics.DrawText(Tr(L"Export"), strongFont, Rect(summary.x + 14.0f, summary.y + 10.0f, summary.width - 28.0f, 24.0f), Rendering::Compose(palette.textPrimary, base), base, left);

		std::wstring sizeText = FormatExportSizeMB(this->estimatedSizeMB) + (this->isSizeKnown ? L"" : Tr(L" (expected)"));
		std::wstring durationText = GetMediaDurationLabel(this->durationSeconds);
		std::wstring fpsText = GetExportFrameRateText(this->request);
		const std::wstring labels[9] = { Tr(L"Video title"), Tr(L"Duration"), Tr(L"Size"), Tr(L"Resolution"), Tr(L"Bitrate"), Tr(L"Codec"), Tr(L"Format"), Tr(L"Color space"), Tr(L"Frame rate") };
		const std::wstring values[9] = { this->request.name, durationText, sizeText, this->resolutionText, this->bitrateText, this->codecText, this->formatText, Tr(kExportColorNames[this->request.colorIndex]), fpsText };
		float rowY = summary.y + 38.0f;
		for (int i = 0; i < 9; i++)
		{
			graphics.DrawText(labels[i], captionFont, Rect(summary.x + 14.0f, rowY, 148.0f, 22.0f), Rendering::Compose(palette.textSecondary, base), base, left);
			graphics.DrawText(values[i], captionFont, Rect(summary.x + 162.0f, rowY, summary.width - 176.0f, 22.0f), Rendering::Compose(palette.textPrimary, base), base, left);
			rowY += 22.0f;
		}

		float footerTop = this->GetInnerTop() + this->headerHeight + this->bodyHeight;
		Color statusColor = this->finished && this->succeeded == false ? palette.critical : palette.textPrimary;
		graphics.DrawText(this->statusText, bodyFont, Rect(this->GetInnerLeft(), footerTop + 2.0f, this->contentWidth - this->padding * 2.0f - 70.0f, 22.0f), Rendering::Compose(statusColor, base), base, left);
		wchar_t percent[32] = {};
		swprintf_s(percent, L"%.1f%%", this->progress * 100.0f);
		graphics.DrawText(percent, bodyFont, Rect(this->GetInnerLeft(), footerTop + 2.0f, this->contentWidth - this->padding * 2.0f, 22.0f), Rendering::Compose(palette.textSecondary, base), base, right);

		Rect bar = this->GetProgressBarBounds();
		graphics.FillRoundedRectangle(Rendering::Compose(palette.subtleFillSecondary, base), bar, 6.0f);
		float fillWidth = bar.width * std::max(0.0f, std::min(1.0f, this->progress));
		if (fillWidth > 1.0f)
			graphics.FillRoundedRectangle(Rendering::Compose(this->finished && this->succeeded == false ? palette.critical : palette.accentDefault, base), Rect(bar.x, bar.y, std::max(10.0f, fillWidth), bar.height), 6.0f);

		Color cancelFill = Rendering::Compose(this->cancelPressed ? palette.controlFillTertiary : (this->cancelHot ? palette.controlFillSecondary : palette.controlFillDefault), base);
		Rect cancelBounds = this->GetCancelButtonBounds();
		graphics.FillRoundedRectangle(cancelFill, cancelBounds, Rendering::controlCornerRadius);
		Rendering::DrawElevationBorder(graphics, cancelBounds, Rendering::controlCornerRadius, palette.controlStrokeDefault, palette.controlStrokeSecondary, 1.0f);
		graphics.DrawText(this->finished ? Tr(L"Close") : Tr(L"Cancel"), captionFont, cancelBounds, Rendering::Compose(palette.textPrimary, cancelFill), base, centered);

		if (this->succeeded == false)
			return;

		Rect doneBounds = this->GetDoneButtonBounds();
		Color doneFill = Rendering::Compose((this->donePressed ? palette.accentTertiary : (this->doneHot ? palette.accentSecondary : palette.accentDefault)), base);
		graphics.FillRoundedRectangle(doneFill, doneBounds, Rendering::controlCornerRadius);
		Rendering::DrawElevationBorder(graphics, doneBounds, Rendering::controlCornerRadius, palette.controlStrokeOnAccentDefault, palette.controlStrokeOnAccentSecondary, 1.0f);
		graphics.DrawText(Tr(L"Show the file"), captionFont, doneBounds, Rendering::Compose(palette.textOnAccentPrimary, doneFill), base, centered);
	}

	void EditorExportProgressPopup::OnMouseMove(const MouseEventArgs& e)
	{
		bool cancelHot = this->GetCancelButtonBounds().Contains(e.location);
		bool doneHot = this->succeeded && this->GetDoneButtonBounds().Contains(e.location);
		if (cancelHot != this->cancelHot || doneHot != this->doneHot)
		{
			this->cancelHot = cancelHot;
			this->doneHot = doneHot;
			this->Invalidate();
		}
	}

	void EditorExportProgressPopup::OnMouseLeave()
	{
		if (this->cancelHot || this->doneHot)
		{
			this->cancelHot = false;
			this->doneHot = false;
			this->Invalidate();
		}
	}

	bool EditorExportProgressPopup::OnMouseDown(const MouseEventArgs& e)
	{
		if (e.button != 1)
			return false;
		/* "Show the file" and "Close" share their place until the export succeeded; only the first one is a done button. */
		if (this->finished && this->succeeded && this->GetDoneButtonBounds().Contains(e.location))
			this->donePressed = true;
		else if (this->GetCancelButtonBounds().Contains(e.location))
			this->cancelPressed = true;
		this->Invalidate();
		return true;
	}

	void EditorExportProgressPopup::OnMouseUp(const MouseEventArgs& e)
	{
		bool donePressed = this->donePressed && this->GetDoneButtonBounds().Contains(e.location);
		bool cancelPressed = this->cancelPressed && this->GetCancelButtonBounds().Contains(e.location);
		this->donePressed = false;
		this->cancelPressed = false;

		if (donePressed && this->succeeded)
		{
			ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + this->filePath + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
			std::function<void()> callback = this->onDismiss;
			if (callback)
				callback();
			return;
		}
		if (cancelPressed)
		{
			if (this->finished)
			{
				std::function<void()> callback = this->onDismiss;
				if (callback)
					callback();
				return;
			}
			std::function<void()> callback = this->onCancel;
			if (callback)
				callback();
		}
		this->Invalidate();
	}
}

std::vector<std::pair<int, LightWinUI3::Rect>> QuickCut::EditorExportPopup::GetAccessibleParts() const
{
	ExportLayout layout;
	BuildLayout(layout);
	std::vector<std::pair<int, Rect>> parts;
	if (openField != ExportFieldId::None)
	{
		Rect menu = GetDropdownBounds(layout);
		int count = (int)GetFieldOptions(openField).size();
		for (int i = 0; i < count; i++)
			parts.push_back({ 200 + i, Rect(menu.x + 4.0f, menu.y + 4.0f + (float)(i - firstOption) * 30.0f, menu.width - 8.0f, 30.0f) });
		return parts;
	}

	parts.push_back({ 3, layout.pathBrowse });
	auto addRows = [&](int first, int last)
	{
		for (const ExportRowLayout& row : layout.rows)
		{
			if (row.dropdown && (int)row.field >= first && (int)row.field <= last)
				parts.push_back({ 100 + (int)row.field, row.control });
		}
	};
	auto addSection = [&](int id, const Rect& check, const Rect& header)
	{
		parts.push_back({ id, check });
		parts.push_back({ id + 1, Rect(check.Right() + 6.0f, header.y, header.Right() - check.Right() - 6.0f, header.height) });
	};
	addRows((int)ExportFieldId::Preset, (int)ExportFieldId::Preset);
	addSection(10, layout.videoCheck, layout.videoHeader);
	addRows((int)ExportFieldId::Resolution, (int)ExportFieldId::FrameRate);
	if (request.videoEnabled && videoExpanded && request.bitrateMode == 3)
	{
		parts.push_back({ 18, layout.customCbr });
		parts.push_back({ 19, layout.customVbr });
	}
	addRows((int)ExportFieldId::Subtitles, (int)ExportFieldId::Lights);
	addSection(12, layout.audioCheck, layout.audioHeader);
	addRows((int)ExportFieldId::AudioFormat, (int)ExportFieldId::Loudness);
	addSection(14, layout.gifCheck, layout.gifHeader);
	addRows((int)ExportFieldId::GifResolution, (int)ExportFieldId::GifLoop);
	addSection(16, layout.apngCheck, layout.apngHeader);
	addRows((int)ExportFieldId::ApngResolution, (int)ExportFieldId::ApngPrediction);
	parts.push_back({ 4, GetQueueButtonBounds() });
	parts.push_back({ 2, layout.cancelButton });
	parts.push_back({ 1, layout.exportButton });
	return parts;
}

int QuickCut::EditorExportPopup::GetAccessiblePartCount() const
{
	return (int)GetAccessibleParts().size();
}

void QuickCut::EditorExportPopup::DescribePart(int part, AccessibleElement& element) const
{
	std::pair<int, Rect> found = GetAccessibleParts()[(size_t)part];
	int id = found.first;
	element.bounds = found.second;
	element.canClick = true;
	if (id >= 200)
	{
		std::vector<std::wstring> options = GetFieldOptions(openField);
		element.role = AccessibleRole::ListItem;
		element.name = options[(size_t)(id - 200)];
		element.selectState = id - 200 == GetFieldSelectedIndex(openField) ? 1 : 0;
		element.position = id - 199;
		element.count = (int)options.size();
		return;
	}
	if (id >= 100)
	{
		ExportFieldId field = (ExportFieldId)(id - 100);
		element.role = AccessibleRole::ComboBox;
		element.name = GetExportFieldLabel(field);
		element.value = GetFieldValueText(field);
		element.isEnabled = IsFieldEnabled(field);
		element.expandState = openField == field ? 1 : 0;
		return;
	}

	element.role = AccessibleRole::Button;
	switch (id)
	{
		case 1: element.name = Tr(L"Export"); element.help = GetSummaryText(); break;
		case 2: element.name = Tr(L"Cancel"); break;
		case 3: element.name = Tr(L"Choose a folder for the export"); break;
		case 4: element.name = Tr(L"Add to the queue"); break;
		case 18:
		case 19:
			element.role = AccessibleRole::RadioButton;
			element.name = Tr(id == 18 ? L"Fixed bitrate" : L"Range from and to");
			element.checkState = (request.customRateControl == 0) == (id == 18) ? 1 : 0;
			break;

		default:
		{
			static const wchar_t* const names[4] = { L"Video", L"Audio", L"Export a GIF", L"Export an APNG" };
			ExportSectionId section = id < 12 ? ExportSectionId::Video : id < 14 ? ExportSectionId::Audio : id < 16 ? ExportSectionId::Gif : ExportSectionId::Apng;
			element.name = Tr(names[(id - 10) / 2]);
			if (id % 2 == 0)
			{
				element.role = AccessibleRole::CheckBox;
				element.checkState = IsSectionEnabled(section) ? 1 : 0;
			}
			else
				element.expandState = IsSectionExpanded(section) ? 1 : 0;
			break;
		}
	}
}

void QuickCut::EditorExportPopup::UseAccessible(int part, AccessibleAction action, const std::wstring& text, double number)
{
	std::vector<std::pair<int, Rect>> parts = GetAccessibleParts();
	if (part < 0 || part >= (int)parts.size())
		return;

	int id = parts[(size_t)part].first;
	if (action == AccessibleAction::ScrollTo)
	{
		if (activePart != part)
			activePart = part;
		Rect form = GetFormBounds();
		const Rect& place = parts[(size_t)part].second;
		if (id >= 200)
		{
			ExportLayout layout;
			BuildLayout(layout);
			int shown = GetShownOptionCount(GetDropdownBounds(layout));
			firstOption = std::max(id - 200 - shown + 1, std::min(id - 200, firstOption));
		}
		else if (id >= 10)
		{
			scrollOffset += place.y < form.y + 72.0f ? place.y - form.y - 72.0f : place.Bottom() > form.Bottom() - 4.0f ? place.Bottom() - form.Bottom() + 4.0f : 0.0f;
			ClampScroll();
			UpdateChildBounds();
		}
		Invalidate();
		return;
	}

	/* The keys go on in the list that opened, and come back to its field. */
	ExportFieldId before = openField;
	if (id >= 200)
		ChooseOption(id - 200);
	else
		Activate(id);
	if (window == nullptr || openField == before)
		return;
	activePart = openField != ExportFieldId::None ? GetFieldSelectedIndex(openField) : -1;
	parts = GetAccessibleParts();
	for (int i = 0; i < (int)parts.size() && openField == ExportFieldId::None; i++)
	{
		if (parts[(size_t)i].first == 100 + (int)before)
			activePart = i;
	}
	Invalidate();
}

int QuickCut::EditorExportProgressPopup::GetAccessiblePartCount() const
{
	return 3;
}

void QuickCut::EditorExportProgressPopup::DescribePart(int part, AccessibleElement& element) const
{
	if (part == 0)
	{
		element.role = AccessibleRole::ProgressBar;
		element.name = statusText;
		element.hasNumber = true;
		element.isReadOnly = true;
		element.number = progress * 100.0f;
		element.maximum = 100.0;
		element.value = std::to_wstring((int)std::lround(progress * 100.0f)) + L" %";
		element.bounds = GetProgressBarBounds();
		return;
	}
	if (part == 1 && (finished == false || succeeded == false))
		return;
	element.role = AccessibleRole::Button;
	element.canClick = true;
	element.name = part == 1 ? Tr(L"Show the file") : finished ? Tr(L"Close") : Tr(L"Cancel");
	element.bounds = part == 1 ? GetDoneButtonBounds() : GetCancelButtonBounds();
}

/* Escape only closes the list when one is open. */
bool QuickCut::EditorExportPopup::OnKeyDown(const KeyEventArgs& e)
{
	if (e.virtualKey != VK_ESCAPE || openField == ExportFieldId::None)
		return NavigateParts(e);

	int closed = 100 + (int)openField;
	openField = ExportFieldId::None;
	std::vector<std::pair<int, Rect>> parts = GetAccessibleParts();
	for (int i = 0; i < (int)parts.size(); i++)
		activePart = parts[(size_t)i].first == closed ? i : activePart;
	UpdateChildBounds();
	Invalidate();
	return true;
}
