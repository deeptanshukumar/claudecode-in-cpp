#include <cstdlib>
#include <iostream>
#include <string>
#include <fstream>
#include <sstream>
#include <cstdio>

#include <cpr/cpr.h>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

std::string read_file(const std::string& file_path) {
    std::ifstream file(file_path);
    if (!file.is_open()) {
        return "Error: Could not open file " + file_path;
    }
    std::stringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

std::string write_file(const std::string& file_path, const std::string& content) {
    std::ofstream file(file_path);
    if (!file.is_open()) {
        return "Error: Could not open file " + file_path + " for writing";
    }
    file << content;
    file.close();
    return "File written successfully";
}

std::string execute_bash(const std::string& command) {
    std::string cmd = command + " 2>&1";
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) {
        return "Error: Could not execute command";
    }
    std::string output;
    char buffer[256];
    while (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
        output += buffer;
    }
    pclose(pipe);
    return output;
}

int main(int argc, char* argv[]) {
    if (argc < 3 || std::string(argv[1]) != "-p") {
        std::cerr << "Expected first argument to be '-p'" << std::endl;
        return 1;
    }

    std::string prompt = argv[2];

    if (prompt.empty()) {
        std::cerr << "Prompt must not be empty" << std::endl;
        return 1;
    }

    const char* api_key_env = std::getenv("OPENROUTER_API_KEY");
    const char* base_url_env = std::getenv("OPENROUTER_BASE_URL");

    std::string api_key = api_key_env ? api_key_env : "";
    std::string base_url = base_url_env ? base_url_env : "https://openrouter.ai/api/v1";

    if (api_key.empty()) {
        std::cerr << "OPENROUTER_API_KEY is not set" << std::endl;
        return 1;
    }

    json tools = json::array({
        {
            {"type", "function"},
            {"function", {
                {"name", "Read"},
                {"description", "Read and return the contents of a file"},
                {"parameters", {
                    {"type", "object"},
                    {"properties", {
                        {"file_path", {
                            {"type", "string"},
                            {"description", "The path to the file to read"}
                        }}
                    }},
                    {"required", json::array({"file_path"})}
                }}
            }}
        },


        {{"type", "function"},
               {"function",
                {{"name", "Write"},
                 {"description", "Write content to a file"},
                 {"parameters",
                  {{"type", "object"},
                   {"required",
                    nlohmann::json::array({"file_path", "content"})},
                   {"properties",
                    {{"file_path",
                      {{"type", "string"},
                       {"description", "The path to the file to write to"}}},
                     {"content",
                      {{"type", "string"},
                       {"description",
                        "The content to write to the file"}}}}}}}}}}
        ,
        {
            {"type", "function"},
            {"function", {
                {"name", "Bash"},
                {"description", "Execute a shell command"},
                {"parameters", {
                    {"type", "object"},
                    {"properties", {
                        {"command", {
                            {"type", "string"},
                            {"description", "The command to execute"}
                        }}
                    }},
                    {"required", json::array({"command"})}
                }}
            }}
        }
    });

    json messages = json::array({
        {{"role", "user"}, {"content", prompt}}
    });

    // Agent loop
    while (true) {
        json request_body = {
            {"model", "anthropic/claude-haiku-4.5"},
            {"messages", messages},
            {"tools", tools}
        };

        cpr::Response response = cpr::Post(
            cpr::Url{base_url + "/chat/completions"},
            cpr::Header{
                {"Authorization", "Bearer " + api_key},
                {"Content-Type", "application/json"}
            },
            cpr::Body{request_body.dump()}
        );

        if (response.status_code != 200) {
            std::cerr << "HTTP error: " << response.status_code << std::endl;
            return 1;
        }

        json result = json::parse(response.text);

        if (!result.contains("choices") || result["choices"].empty()) {
            std::cerr << "No choices in response" << std::endl;
            return 1;
        }

        json message = result["choices"][0]["message"];
        
        // Add assistant message to conversation
        messages.push_back(message);

        // Check if there are tool calls
        if (message.contains("tool_calls") && !message["tool_calls"].is_null()) {
            // Execute each tool call
            for (const auto& tool_call : message["tool_calls"]) {
                std::string tool_name = tool_call["function"]["name"];
                json arguments = json::parse(tool_call["function"]["arguments"].get<std::string>());
                std::string tool_call_id = tool_call["id"];

                std::string tool_result;
                if (tool_name == "Read") {
                    std::string file_path = arguments["file_path"];
                    tool_result = read_file(file_path);
                } else if (tool_name == "Write") {
                    std::string file_path = arguments["file_path"];
                    std::string content = arguments["content"];
                    tool_result = write_file(file_path, content);
                } else if (tool_name == "Bash") {
                    std::string command = arguments["command"];
                    tool_result = execute_bash(command);
                }

                // Add tool result to messages
                messages.push_back({
                    {"role", "tool"},
                    {"tool_call_id", tool_call_id},
                    {"content", tool_result}
                });
            }
            // Continue loop to get next response
        } else {
            // No tool calls, output the content
            if (message.contains("content") && !message["content"].is_null()) {
                std::cout << message["content"].get<std::string>();
            }
            break;
        }
    }

    return 0;
}
