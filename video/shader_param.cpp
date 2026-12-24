// A preset's parameters put in the order its passes declare them
// (shader_param.h).

#include "shader_param.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#include "host_fs.h"
#include "shader_chain_common.h"

constexpr uint32_t MAX_DEPTH = 8;   // #reference and #include inside each other

// The word at `at`, quotes taken off; blanks before it skipped.
static std::string word_at(const std::string* line, size_t at)
{
    while (at < line->size() && ((*line)[at] == ' ' || (*line)[at] == '\t'))
    {
        at++;
    }
    if (at < line->size() && (*line)[at] == '"')
    {
        size_t end = line->find('"', at + 1);
        return end == std::string::npos ? std::string() : line->substr(at + 1, end - at - 1);
    }
    size_t end = at;
    while (end < line->size() && (*line)[end] != ' ' && (*line)[end] != '\t' && (*line)[end] != '\r')
    {
        end++;
    }
    return line->substr(at, end - at);
}

// After `keyword` at the line's start, else npos.
static size_t after(const std::string* line, const char* keyword)
{
    size_t start = line->find_first_not_of(" \t");
    size_t length = std::strlen(keyword);
    return start != std::string::npos && line->compare(start, length, keyword) == 0 ? start + length : std::string::npos;
}

// "shader0 = file" (a pass, not shaders / shader0_x): its file.
static bool pass_file(const std::string* line, std::string* file)
{
    size_t at = after(line, "shader");
    if (at == std::string::npos || at >= line->size() || !std::isdigit(static_cast<unsigned char>((*line)[at])))
    {
        return false;
    }
    while (at < line->size() && std::isdigit(static_cast<unsigned char>((*line)[at])))
    {
        at++;
    }
    at = line->find_first_not_of(" \t", at);
    if (at == std::string::npos || (*line)[at] != '=')
    {
        return false;
    }
    *file = word_at(line, at + 1);
    return !file->empty();
}

static void scan(const std::string* path, uint32_t depth, std::vector<std::string>* names)
{
    if (depth > MAX_DEPTH)
    {
        return;
    }
    std::string text;
    if (host_fs_exists(path->c_str()))   // (a missing file isn't worth a log line here)
    {
        shader_read_text(path->c_str(), &text);
    }
    size_t start = 0;
    while (start < text.size())
    {
        size_t end = text.find('\n', start);
        end = end == std::string::npos ? text.size() : end;
        std::string line = text.substr(start, end - start);
        start = end + 1;
        std::string file;
        size_t at = after(&line, "#pragma parameter");
        if (at != std::string::npos)
        {
            names->push_back(word_at(&line, at));
            continue;
        }
        at = after(&line, "#reference");
        at = at == std::string::npos ? after(&line, "#include") : at;
        if (at != std::string::npos)
        {
            file = word_at(&line, at);
        }
        if (!file.empty() || pass_file(&line, &file))
        {
            std::string next;
            shader_path_beside(path->c_str(), file.c_str(), &next);
            scan(&next, depth + 1, names);
        }
    }
}

static size_t place(const std::vector<std::string>* names, const std::string* name)
{
    return static_cast<size_t>(std::find(names->begin(), names->end(), *name) - names->begin());
}

static bool by_name(const ShaderParam& a, const ShaderParam& b)
{
    return a.name < b.name;
}

void shader_params_sort(std::vector<ShaderParam>* params, const char* preset_path)
{
    std::sort(params->begin(), params->end(), by_name);
    std::vector<std::string> names;
    std::string preset = preset_path;
    scan(&preset, 0, &names);
    std::vector<ShaderParam> sorted;
    for (size_t n = 0; n < names.size(); n++)
    {
        if (place(&names, &names[n]) != n)
        {
            continue;   // declared again in another pass
        }
        for (size_t i = 0; i < params->size(); i++)
        {
            if ((*params)[i].name == names[n])
            {
                sorted.push_back((*params)[i]);
            }
        }
    }
    for (size_t i = 0; i < params->size(); i++)
    {
        if (place(&names, &(*params)[i].name) == names.size())
        {
            sorted.push_back((*params)[i]);
        }
    }
    *params = sorted;
}
