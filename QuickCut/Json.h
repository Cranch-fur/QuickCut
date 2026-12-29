#pragma once
#include <string>
#include <utility>
#include <vector>






/* A small JSON reader and writer: for the reports of the programs QuickCut works with, and for the AI agents that work with QuickCut. */
namespace QuickCut
{
	struct JsonValue
	{
		enum class Type
		{
			Null,
			Bool,
			Number,
			String,
			Array,
			Object,
		};

		Type type = Type::Null;
		bool boolean = false;
		double number = 0.0;
		std::string string;
		std::vector<JsonValue> array;
		std::vector<std::pair<std::string, JsonValue>> object;

		const JsonValue* Find(const char* key) const
		{
			if (this->type != Type::Object)
				return nullptr;

			for (const auto& entry : this->object)
			{
				if (entry.first == key)
					return &entry.second;
			}

			return nullptr;
		}

		/* Behind what's already in the object. */
		JsonValue& Set(const char* key, JsonValue value)
		{
			this->type = Type::Object;
			this->object.emplace_back(key, std::move(value));
			return *this;
		}

		JsonValue& Add(JsonValue value)
		{
			this->type = Type::Array;
			this->array.push_back(std::move(value));
			return *this;
		}
	};




	/* Reads UTF-8 text, for the reports of ffprobe and whisper. */
	class JsonReader
	{
	private:
		const std::string& text;
		size_t position = 0;

		void SkipWhitespace()
		{
			while (this->position < this->text.size())
			{
				char character = this->text[this->position];
				if (character != ' ' && character != '\t' && character != '\r' && character != '\n')
					break;
				this->position++;
			}
		}

		static void AppendUtf8(std::string& target, unsigned int codePoint)
		{
			if (codePoint <= 0x7F)
				target.push_back((char)codePoint);
			else if (codePoint <= 0x7FF)
			{
				target.push_back((char)(0xC0 | (codePoint >> 6)));
				target.push_back((char)(0x80 | (codePoint & 0x3F)));
			}
			else if (codePoint <= 0xFFFF)
			{
				target.push_back((char)(0xE0 | (codePoint >> 12)));
				target.push_back((char)(0x80 | ((codePoint >> 6) & 0x3F)));
				target.push_back((char)(0x80 | (codePoint & 0x3F)));
			}
			else
			{
				target.push_back((char)(0xF0 | (codePoint >> 18)));
				target.push_back((char)(0x80 | ((codePoint >> 12) & 0x3F)));
				target.push_back((char)(0x80 | ((codePoint >> 6) & 0x3F)));
				target.push_back((char)(0x80 | (codePoint & 0x3F)));
			}
		}

		bool ReadHex4(unsigned int& value)
		{
			if (this->position + 4 > this->text.size())
				return false;

			value = 0;
			for (int i = 0; i < 4; i++)
			{
				char character = this->text[this->position++];
				value <<= 4;
				if (character >= '0' && character <= '9')
					value |= (unsigned int)(character - '0');
				else if (character >= 'a' && character <= 'f')
					value |= (unsigned int)(character - 'a' + 10);
				else if (character >= 'A' && character <= 'F')
					value |= (unsigned int)(character - 'A' + 10);
				else
					return false;
			}

			return true;
		}

		bool ParseString(std::string& target)
		{
			if (this->position >= this->text.size() || this->text[this->position] != '"')
				return false;
			this->position++;

			target.clear();
			while (this->position < this->text.size())
			{
				char character = this->text[this->position++];
				if (character == '"')
					return true;

				if (character != '\\')
				{
					target.push_back(character);
					continue;
				}

				if (this->position >= this->text.size())
					return false;

				char escape = this->text[this->position++];
				switch (escape)
				{
					case '"': target.push_back('"'); break;
					case '\\': target.push_back('\\'); break;
					case '/': target.push_back('/'); break;
					case 'b': target.push_back('\b'); break;
					case 'f': target.push_back('\f'); break;
					case 'n': target.push_back('\n'); break;
					case 'r': target.push_back('\r'); break;
					case 't': target.push_back('\t'); break;
					case 'u':
					{
						unsigned int codePoint = 0;
						if (ReadHex4(codePoint) == false)
							return false;

						if (codePoint >= 0xD800 && codePoint <= 0xDBFF && this->position + 6 <= this->text.size() && this->text[this->position] == '\\' && this->text[this->position + 1] == 'u')
						{
							size_t saved = this->position;
							this->position += 2;
							unsigned int low = 0;
							if (ReadHex4(low) && low >= 0xDC00 && low <= 0xDFFF)
								codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
							else
								this->position = saved;
						}

						AppendUtf8(target, codePoint);
						break;
					}

					default:
						return false;
				}
			}

			return false;
		}

		bool ParseNumber(JsonValue& target)
		{
			size_t start = this->position;
			if (this->position < this->text.size() && this->text[this->position] == '-')
				this->position++;

			while (this->position < this->text.size() && this->text[this->position] >= '0' && this->text[this->position] <= '9')
				this->position++;

			if (this->position < this->text.size() && this->text[this->position] == '.')
			{
				this->position++;
				while (this->position < this->text.size() && this->text[this->position] >= '0' && this->text[this->position] <= '9')
					this->position++;
			}

			if (this->position < this->text.size() && (this->text[this->position] == 'e' || this->text[this->position] == 'E'))
			{
				this->position++;
				if (this->position < this->text.size() && (this->text[this->position] == '+' || this->text[this->position] == '-'))
					this->position++;
				while (this->position < this->text.size() && this->text[this->position] >= '0' && this->text[this->position] <= '9')
					this->position++;
			}

			if (this->position == start)
				return false;

			std::string numberText = this->text.substr(start, this->position - start);
			target.type = JsonValue::Type::Number;
			target.number = std::strtod(numberText.c_str(), nullptr);
			return true;
		}

		bool ParseArray(JsonValue& target)
		{
			this->position++;
			target.type = JsonValue::Type::Array;
			this->SkipWhitespace();
			if (this->position < this->text.size() && this->text[this->position] == ']')
			{
				this->position++;
				return true;
			}

			while (this->position < this->text.size())
			{
				JsonValue element;
				if (ParseValue(element) == false)
					return false;
				target.array.push_back(std::move(element));

				this->SkipWhitespace();
				if (this->position >= this->text.size())
					return false;
				if (this->text[this->position] == ',')
				{
					this->position++;
					this->SkipWhitespace();
					continue;
				}
				if (this->text[this->position] == ']')
				{
					this->position++;
					return true;
				}

				return false;
			}

			return false;
		}

		bool ParseObject(JsonValue& target)
		{
			this->position++;
			target.type = JsonValue::Type::Object;
			this->SkipWhitespace();
			if (this->position < this->text.size() && this->text[this->position] == '}')
			{
				this->position++;
				return true;
			}

			while (this->position < this->text.size())
			{
				this->SkipWhitespace();
				std::string key;
				if (ParseString(key) == false)
					return false;

				this->SkipWhitespace();
				if (this->position >= this->text.size() || this->text[this->position] != ':')
					return false;
				this->position++;
				this->SkipWhitespace();

				JsonValue value;
				if (ParseValue(value) == false)
					return false;
				target.object.emplace_back(std::move(key), std::move(value));

				this->SkipWhitespace();
				if (this->position >= this->text.size())
					return false;
				if (this->text[this->position] == ',')
				{
					this->position++;
					continue;
				}
				if (this->text[this->position] == '}')
				{
					this->position++;
					return true;
				}

				return false;
			}

			return false;
		}

		bool ParseValue(JsonValue& target)
		{
			this->SkipWhitespace();
			if (this->position >= this->text.size())
				return false;

			char character = this->text[this->position];
			if (character == '{')
				return ParseObject(target);
			if (character == '[')
				return ParseArray(target);
			if (character == '"')
			{
				target.type = JsonValue::Type::String;
				return ParseString(target.string);
			}
			if (character == '-' || (character >= '0' && character <= '9'))
				return ParseNumber(target);
			if (this->text.compare(this->position, 4, "true") == 0)
			{
				this->position += 4;
				target.type = JsonValue::Type::Bool;
				target.boolean = true;
				return true;
			}
			if (this->text.compare(this->position, 5, "false") == 0)
			{
				this->position += 5;
				target.type = JsonValue::Type::Bool;
				target.boolean = false;
				return true;
			}
			if (this->text.compare(this->position, 4, "null") == 0)
			{
				this->position += 4;
				target.type = JsonValue::Type::Null;
				return true;
			}

			return false;
		}


	public:
		explicit JsonReader(const std::string& text) : text(text)
		{
		}

		bool Parse(JsonValue& target)
		{
			if (ParseValue(target) == false)
				return false;
			this->SkipWhitespace();
			return this->position == this->text.size();
		}
	};




	/* A value of an object, or the fallback when it isn't there or is of another kind. */
	std::string JsonString(const JsonValue* object, const char* key, const char* fallback = "");
	double JsonNumber(const JsonValue* object, const char* key, double fallback = 0.0);

	/* New values. Numbers are rounded to thousandths, that's enough for seconds and percents. */
	JsonValue JsonText(const std::string& text);
	JsonValue JsonText(const std::wstring& text);
	JsonValue JsonNumber(double number);
	JsonValue JsonBool(bool isTrue);
	JsonValue JsonArray();
	JsonValue JsonObject();

	/* UTF-8 in a single line. */
	std::string WriteJson(const JsonValue& value);
}
