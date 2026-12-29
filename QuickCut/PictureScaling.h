#pragma once
#include <vector>

#include "Core/Graphics.h"






/* The ways to enlarge a picture that need no special graphics card. The pixels are BGRA, all cores work on them. */
namespace QuickCut
{
	enum class ScalingKernel
	{
		Nearest,
		Bilinear,
		Bicubic,
		Lanczos,
	};

	void ScalePicture(ScalingKernel kernel, const std::vector<BYTE>& source, int sourceWidth, int sourceHeight, std::vector<BYTE>& target, int width, int height);
	void ScalePicture(ScalingKernel kernel, const std::vector<unsigned short>& source, int sourceWidth, int sourceHeight, std::vector<unsigned short>& target, int width, int height); // 16 bits per color, for HDR.

	/* AMD's FSR 1: finds the direction of every edge and sharpens along it. It looks at a single picture, so it can't flicker or leave trails. */
	void ScalePictureFsr1(const std::vector<BYTE>& source, int sourceWidth, int sourceHeight, std::vector<BYTE>& target, int width, int height);

	/* RCAS, the sharpening of FSR 1, from 0 to 1. It never makes a pixel brighter or darker than its neighbors. */
	void SharpenPicture(std::vector<BYTE>& pixels, int width, int height, float sharpness);

	/* CAS, from 0 to 1. The less contrast there is around a pixel, the more it's sharpened. */
	void SharpenPictureCas(std::vector<BYTE>& pixels, int width, int height, float sharpness);
}
