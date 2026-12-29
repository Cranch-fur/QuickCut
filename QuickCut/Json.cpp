#include "Json.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>






std::string QuickCut::JsonString(const JsonValue* object, const char* key, const char* fallback)
{
	const JsonValue* value = object != nullptr ? object->Find(key) : nullptr;
	if (value == nullptr || value->type != JsonValue::Type::String)
		return fallback;
	return value->string;
}

double QuickCut::JsonNumber(const JsonValue* object, const char* key, double fallback)
{
	const JsonValue* value = object != nullptr ? object->Find(key) : nullptr;
	if (value == nullptr)
		return fallback;
	if (value->type == JsonValue::Type::Number)
		return value->number;
	if (value->type == JsonValue::Type::String)
	{
		char* end = nullptr;
		double parsed = std::strtod(value->string.c_str(), &end);
		return end != value->string.c_str() ? parsed : fallback;
	}

	return fallback;
}

QuickCut::JsonValue QuickCut::JsonText(const std::string& text)
{
	JsonValue value;
	value.type = JsonValue::Type::String;
	value.string = text;
	return value;
}

QuickCut::JsonValue QuickCut::JsonText(const std::wstring& text)
{
	int length = text.empty() ? 0 : WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
	std::string bytes((size_t)length, '\0');
	if (length > 0)
		WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), bytes.data(), length, nullptr, nullptr);
	return JsonText(bytes);
}

QuickCut::JsonValue QuickCut::JsonNumber(double number)
{
	JsonValue value;
	value.type = JsonValue::Type::Number;
	value.number = std::isfinite(number) ? number : 0.0;
	return value;
}

QuickCut::JsonValue QuickCut::JsonBool(bool isTrue)
{
	JsonValue value;
	value.type = JsonValue::Type::Bool;
	value.boolean = isTrue;
	return value;
}

QuickCut::JsonValue QuickCut::JsonArray()
{
	JsonValue value;
	value.type = JsonValue::Type::Array;
	return value;
}

QuickCut::JsonValue QuickCut::JsonObject()
{
	JsonValue value;
	value.type = JsonValue::Type::Object;
	return value;
}

static void WriteString(const std::string& text, std::string& target)
{
	target += '"';
	for (char character : text)
	{
		if (character == '"' || character == '\\')
		{
			target += '\\';
			target += character;
		}
		else if (character == '\n')
			target += "\\n";
		else if ((unsigned char)character < 0x20)
		{
			char code[8] = {};
			snprintf(code, sizeof(code), "\\u%04x", (unsigned int)(unsigned char)character);
			target += code;
		}
		else
			target += character;
	}
	target += '"';
}

static void WriteValue(const QuickCut::JsonValue& value, std::string& target)
{
	using Type = QuickCut::JsonValue::Type;
	switch (value.type)
	{
		case Type::Null: target += "null"; break;
		case Type::Bool: target += value.boolean ? "true" : "false"; break;
		case Type::String: WriteString(value.string, target); break;

		case Type::Number:
		{
			/* Whole numbers stay whole, the ids of requests have to come back as they were. */
			char text[64] = {};
			if (std::fabs(value.number) < 9.0e15)
				snprintf(text, sizeof(text), "%.3f", value.number);
			else
				snprintf(text, sizeof(text), "%.17g", value.number);
			std::string number = text;
			if (number.find('.') != std::string::npos && number.find('e') == std::string::npos)
			{
				number.erase(number.find_last_not_of('0') + 1);
				if (number.back() == '.')
					number.pop_back();
			}
			target += number == "-0" ? "0" : number;
			break;
		}

		case Type::Array:
			target += '[';
			for (size_t i = 0; i < value.array.size(); i++)
			{
				if (i > 0)
					target += ',';
				WriteValue(value.array[i], target);
			}
			target += ']';
			break;

		case Type::Object:
			target += '{';
			for (size_t i = 0; i < value.object.size(); i++)
			{
				if (i > 0)
					target += ',';
				WriteString(value.object[i].first, target);
				target += ':';
				WriteValue(value.object[i].second, target);
			}
			target += '}';
			break;
	}
}

std::string QuickCut::WriteJson(const JsonValue& value)
{
	std::string text;
	WriteValue(value, text);
	return text;
}
