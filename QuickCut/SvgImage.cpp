#define NANOSVG_IMPLEMENTATION
#define NANOSVGRAST_IMPLEMENTATION
#include "SvgImage.h"



namespace
{
	bool ReadSvgFile(const std::wstring& path, std::vector<char>& data)
	{
		FILE* file = nullptr;
		if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || file == nullptr)
			return false;

		std::fseek(file, 0, SEEK_END);
		long size = std::ftell(file);
		std::fseek(file, 0, SEEK_SET);
		if (size <= 0 || size > 32 * 1024 * 1024)
		{
			std::fclose(file);
			return false;
		}

		data.resize((size_t)size + 1);
		size_t read = std::fread(data.data(), 1, (size_t)size, file);
		std::fclose(file);
		data[read] = '\0';
		data.resize(read + 1);
		return read > 0;
	}

	NSVGimage* ParseSvgDocument(const std::wstring& path, std::vector<char>& buffer)
	{
		if (ReadSvgFile(path, buffer) == false)
			return nullptr;

		return nsvgParse(buffer.data(), "px", 96.0f);
	}
}




bool QuickCut::ProbeSvgImage(const std::wstring& path, SvgImageInfo& info)
{
	info = SvgImageInfo();
	std::vector<char> buffer;
	NSVGimage* image = ParseSvgDocument(path, buffer);
	if (image == nullptr)
		return false;

	float width = image->width;
	float height = image->height;
	if (width <= 0.0f || height <= 0.0f || std::isfinite(width) == false || std::isfinite(height) == false)
	{
		width = 512.0f;
		height = 512.0f;
	}

	info.width = width;
	info.height = height;
	info.ok = true;
	nsvgDelete(image);
	return true;
}




bool QuickCut::RasterizeSvgImage(const std::wstring& path, int maxWidth, int maxHeight, std::vector<uint8_t>& bgra, int& width, int& height)
{
	bgra.clear();
	width = 0;
	height = 0;
	maxWidth = std::max(2, maxWidth);
	maxHeight = std::max(2, maxHeight);

	std::vector<char> buffer;
	NSVGimage* image = ParseSvgDocument(path, buffer);
	if (image == nullptr)
		return false;

	float sourceWidth = image->width > 0.0f && std::isfinite(image->width) ? image->width : 512.0f;
	float sourceHeight = image->height > 0.0f && std::isfinite(image->height) ? image->height : 512.0f;
	float scale = std::min((float)maxWidth / sourceWidth, (float)maxHeight / sourceHeight);
	scale = std::min(scale, 16.0f);
	if (scale <= 0.0f || std::isfinite(scale) == false)
		scale = 1.0f;

	int outputWidth = std::max(2, std::min(maxWidth, (int)std::lround(sourceWidth * scale)));
	int outputHeight = std::max(2, std::min(maxHeight, (int)std::lround(sourceHeight * scale)));

	NSVGrasterizer* rasterizer = nsvgCreateRasterizer();
	if (rasterizer == nullptr)
	{
		nsvgDelete(image);
		return false;
	}

	bgra.assign((size_t)outputWidth * (size_t)outputHeight * 4, 0);
	nsvgRasterize(rasterizer, image, 0.0f, 0.0f, scale, bgra.data(), outputWidth, outputHeight, outputWidth * 4);
	nsvgDeleteRasterizer(rasterizer);
	nsvgDelete(image);

	/* nanosvg writes RGBA bytes, GDI+ expects BGRA. */
	for (size_t i = 0; i + 3 < bgra.size(); i += 4)
		std::swap(bgra[i], bgra[i + 2]);

	width = outputWidth;
	height = outputHeight;
	return true;
}
