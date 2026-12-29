#pragma once
#include <functional>
#include <string>
#include <vector>

#include "Json.h"






/*
	The Model Context Protocol, with which AI agents such as Claude or Cursor use the tools of other programs.
	The agent starts "QuickCut.exe --mcp" and sends a line of JSON for every request. The revision of July 2026 is understood, and the older ones that begin with a greeting.
*/
namespace QuickCut
{
	/* The texts are read by the agents and not by the user, so they aren't translated. */
	struct AgentTool
	{
		const char* name;
		const char* title;
		const char* description;
		const char* schema;       // Of its arguments, a JSON schema.
		bool isReadOnly;          // Nothing in the project changes.
	};

	const std::vector<AgentTool>& GetAgentTools();
	const AgentTool* FindAgentTool(const std::string& name);

	/* What's wrong with the arguments, empty when they fit to the schema. Agents make mistakes and learn from the answer. */
	std::string CheckAgentArguments(const AgentTool& tool, const JsonValue& arguments);




	/* What a tool gives back: texts and pictures. */
	struct AgentAnswer
	{
		JsonValue content = JsonArray();
		bool isError = false;
		bool isRunning = false; // Of the tool "get_task": it isn't finished yet.

		void AddText(const std::string& text);
		void AddPicture(const std::vector<unsigned char>& bytes, const char* mimeType);

		static AgentAnswer Problem(const std::string& text);

		/* As it goes from the editor to the program the agent has started. */
		std::string ToText() const;
		static bool FromText(const std::string& text, AgentAnswer& answer);
	};




	class AgentProtocol
	{
	private:
		std::string GetMethodResult(const std::string& method, const JsonValue* params, const JsonValue& id, bool isModern);


	public:
		/* Carries a tool out. The id is the one of the request as it's written, for stopping it. */
		std::function<AgentAnswer(const std::string&, const JsonValue&, const std::string&)> onCall;
		std::function<void(const std::string&)> onCanceled;


		/* The answer to a line, empty when there is none. */
		std::string Answer(const std::string& line);

		/* Whether the line calls a tool. That can take long, everything else is answered at once. */
		static bool IsCall(const std::string& line);
	};
}
