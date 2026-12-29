#include "SpeechVoices.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <oleauto.h>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")






/*
	The speech interface of Windows (SAPI 5) by its names, so no header or library of the SDK is needed.
*/
namespace QuickCut
{
	/* A value of the interface that's released by itself. */
	class SpeechValue
	{
	public:
		VARIANT value;


		SpeechValue() { VariantInit(&value); }
		explicit SpeechValue(long number) { VariantInit(&value); value.vt = VT_I4; value.lVal = number; }
		explicit SpeechValue(const std::wstring& text) { VariantInit(&value); value.vt = VT_BSTR; value.bstrVal = SysAllocStringLen(text.data(), (UINT)text.size()); }
		explicit SpeechValue(IDispatch* object) { VariantInit(&value); value.vt = VT_DISPATCH; value.pdispVal = object; if (object != nullptr) object->AddRef(); }
		SpeechValue(const SpeechValue& other) { VariantInit(&value); VariantCopy(&value, const_cast<VARIANT*>(&other.value)); }
		SpeechValue& operator=(const SpeechValue& other) { if (this != &other) VariantCopy(&value, const_cast<VARIANT*>(&other.value)); return *this; }
		~SpeechValue() { VariantClear(&value); }

		IDispatch* GetObject() const { return value.vt == VT_DISPATCH ? value.pdispVal : nullptr; }
		long GetNumber() const { return value.vt == VT_I4 ? value.lVal : value.vt == VT_I2 ? value.iVal : 0; }
		std::wstring GetText() const { return value.vt == VT_BSTR && value.bstrVal != nullptr ? std::wstring(value.bstrVal, SysStringLen(value.bstrVal)) : L""; }
	};

	/* The calls need COM on their thread. */
	class SpeechApartment
	{
	private:
		HRESULT result;


	public:
		SpeechApartment() : result(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}
		~SpeechApartment() { if (SUCCEEDED(result)) CoUninitialize(); }
	};

	/* Calls a method or reads or sets a property. Nothing comes back when it fails. */
	static bool Invoke(IDispatch* object, const wchar_t* name, WORD kind, std::initializer_list<SpeechValue> arguments, SpeechValue& result)
	{
		if (object == nullptr)
			return false;

		DISPID id = 0;
		LPOLESTR text = const_cast<LPOLESTR>(name);
		if (FAILED(object->GetIDsOfNames(IID_NULL, &text, 1, LOCALE_USER_DEFAULT, &id)))
			return false;

		std::vector<VARIANT> values;
		for (const SpeechValue& argument : arguments)
			values.insert(values.begin(), argument.value); // They're passed from the last to the first.
		DISPPARAMS parameters = {};
		DISPID named = DISPID_PROPERTYPUT;
		parameters.rgvarg = values.empty() ? nullptr : values.data();
		parameters.cArgs = (UINT)values.size();
		if ((kind & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF)) != 0)
		{
			parameters.rgdispidNamedArgs = &named;
			parameters.cNamedArgs = 1;
		}
		return SUCCEEDED(object->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, kind, &parameters, &result.value, nullptr, nullptr));
	}

	static SpeechValue Call(IDispatch* object, const wchar_t* name, std::initializer_list<SpeechValue> arguments = {})
	{
		SpeechValue result;
		Invoke(object, name, DISPATCH_METHOD | DISPATCH_PROPERTYGET, arguments, result);
		return result;
	}

	static SpeechValue CreateObject(const wchar_t* name)
	{
		SpeechValue result;
		CLSID identifier = {};
		IDispatch* object = nullptr;
		if (SUCCEEDED(CLSIDFromProgID(name, &identifier)) && SUCCEEDED(CoCreateInstance(identifier, nullptr, CLSCTX_ALL, IID_IDispatch, (void**)&object)))
		{
			result.value.vt = VT_DISPATCH;
			result.value.pdispVal = object;
		}
		return result;
	}

	/* The classic voices and the newer ones of Windows 10 and 11 are in two places. */
	static const wchar_t* const voiceCategories[2] = { L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\Voices", L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech_OneCore\\Voices" };

	static std::vector<SpeechValue> GetTokens()
	{
		std::vector<SpeechValue> tokens;
		for (const wchar_t* path : voiceCategories)
		{
			SpeechValue category = CreateObject(L"SAPI.SpObjectTokenCategory");
			SpeechValue ignored;
			if (Invoke(category.GetObject(), L"SetId", DISPATCH_METHOD, { SpeechValue(std::wstring(path)), SpeechValue(0L) }, ignored) == false)
				continue;

			SpeechValue found = Call(category.GetObject(), L"EnumerateTokens");
			long count = Call(found.GetObject(), L"Count").GetNumber();
			for (long i = 0; i < count; i++)
			{
				SpeechValue token = Call(found.GetObject(), L"Item", { SpeechValue(i) });
				if (token.GetObject() != nullptr)
					tokens.push_back(token);
			}
		}
		return tokens;
	}

	static std::wstring EscapeXml(const std::wstring& text)
	{
		std::wstring result;
		for (wchar_t character : text)
		{
			if (character == L'&')
				result += L"&amp;";
			else if (character == L'<')
				result += L"&lt;";
			else if (character == L'>')
				result += L"&gt;";
			else
				result += character;
		}
		return result;
	}
}

const std::vector<QuickCut::SpeechVoice>& QuickCut::GetSpeechVoices()
{
	static const std::vector<SpeechVoice> voices = []()
	{
		std::vector<SpeechVoice> result;
		SpeechApartment apartment;
		for (const SpeechValue& token : GetTokens())
		{
			SpeechVoice voice;
			voice.id = Call(token.GetObject(), L"Id").GetText();
			voice.name = Call(token.GetObject(), L"GetDescription").GetText();
			voice.isFemale = Call(token.GetObject(), L"GetAttribute", { SpeechValue(std::wstring(L"Gender")) }).GetText() == L"Female";
			std::wstring language = Call(token.GetObject(), L"GetAttribute", { SpeechValue(std::wstring(L"Language")) }).GetText();

			/* "Microsoft Irina Desktop - Russian" is shown as "Irina". */
			size_t dash = voice.name.find(L" - ");
			if (dash != std::wstring::npos)
				voice.name = voice.name.substr(0, dash);
			for (const wchar_t* part : { L"Microsoft ", L" Desktop", L" Mobile" })
			{
				size_t place = voice.name.find(part);
				if (place != std::wstring::npos)
					voice.name.erase(place, wcslen(part));
			}

			wchar_t name[128] = {};
			LCID locale = MAKELCID((LANGID)std::wcstoul(language.c_str(), nullptr, 16), SORT_DEFAULT);
			if (GetLocaleInfoW(locale, LOCALE_SLANGUAGE, name, 128) > 0)
				voice.language = name;
			else
				voice.language = L"-";

			/* Many voices are in both places. */
			bool isKnown = std::any_of(result.begin(), result.end(), [&voice](const SpeechVoice& other) { return other.name == voice.name && other.language == voice.language; });
			if (voice.id.empty() == false && voice.name.empty() == false && isKnown == false)
				result.push_back(voice);
		}
		return result;
	}();

	return voices;
}

bool QuickCut::CreateSpeech(const std::wstring& text, const std::wstring& voice, float speed, float pitch, const std::wstring& path)
{
	SpeechApartment apartment;
	SpeechValue speaker = CreateObject(L"SAPI.SpVoice");
	SpeechValue stream = CreateObject(L"SAPI.SpFileStream");
	SpeechValue format = CreateObject(L"SAPI.SpAudioFormat");
	SpeechValue ignored;
	if (speaker.GetObject() == nullptr || stream.GetObject() == nullptr)
		return false;

	for (const SpeechValue& token : GetTokens())
	{
		if (Call(token.GetObject(), L"Id").GetText() == voice)
			Invoke(speaker.GetObject(), L"Voice", DISPATCH_PROPERTYPUTREF, { token }, ignored);
	}

	/* 39 = 48000 Hz, 16 bits, stereo. -10 is a third of the speed and 10 three times of it. */
	Invoke(format.GetObject(), L"Type", DISPATCH_PROPERTYPUT, { SpeechValue(39L) }, ignored);
	Invoke(stream.GetObject(), L"Format", DISPATCH_PROPERTYPUTREF, { format }, ignored);
	Invoke(speaker.GetObject(), L"Rate", DISPATCH_PROPERTYPUT, { SpeechValue((long)std::lround(std::log(std::max(0.34f, speed)) / std::log(3.0f) * 10.0f)) }, ignored);
	if (Invoke(stream.GetObject(), L"Open", DISPATCH_METHOD, { SpeechValue(path), SpeechValue(3L), SpeechValue(0L) }, ignored) == false)
		return false;

	Invoke(speaker.GetObject(), L"AllowAudioOutputFormatChangesOnNextSet", DISPATCH_PROPERTYPUT, { SpeechValue(0L) }, ignored);
	bool isDone = Invoke(speaker.GetObject(), L"AudioOutputStream", DISPATCH_PROPERTYPUTREF, { stream }, ignored);
	std::wstring marked = L"<pitch absmiddle=\"" + std::to_wstring((int)std::lround(pitch)) + L"\">" + EscapeXml(text) + L"</pitch>";
	isDone = isDone && Invoke(speaker.GetObject(), L"Speak", DISPATCH_METHOD, { SpeechValue(marked), SpeechValue(8L) }, ignored); // 8 = with XML.
	Invoke(stream.GetObject(), L"Close", DISPATCH_METHOD, {}, ignored);
	return isDone;
}
