// SPDX-License-Identifier: GPL-3.0-or-later
// A small JSON reader, enough for the file the extension reads beside its DLL (fog_styles.json): objects, arrays, strings (a
// \u escape kept as '?'), numbers, true, false, null; no comments. Header only.

#pragma once

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace scene::json
{
    struct Member;

    struct Value
    {
        enum Kind { Null, Bool, Number, String, Array, Object } kind = Null;
        double number = 0.0;
        bool boolean = false;
        std::string text;
        std::vector<Value> items;
        std::vector<Member> members;

        const Value* Get(std::string_view key) const;
    };

    /// One member of an object.
    struct Member
    {
        std::string key;
        Value value;
    };

    inline const Value* Value::Get(std::string_view key) const
    {
        for (const Member& member : members)
            if (member.key == key)
                return &member.value;
        return nullptr;
    }

    class Reader
    {
    public:
        explicit Reader(std::string_view text) : m_text(text) {}

        bool Parse(Value& out)
        {
            if (!ReadValue(out, 0))
                return false;
            Skip();
            return m_at == m_text.size() || Fail("text after the value");
        }

        std::string error;

    private:
        bool Fail(const char* why)
        {
            if (error.empty())
                error = std::string(why) + " at byte " + std::to_string(m_at);
            return false;
        }

        void Skip()
        {
            while (m_at < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_at])))
                ++m_at;
        }

        bool Eat(char c)
        {
            Skip();
            if (m_at < m_text.size() && m_text[m_at] == c)
            {
                ++m_at;
                return true;
            }
            return false;
        }

        bool ReadString(std::string& out)
        {
            if (!Eat('"'))
                return Fail("a string expected");
            while (m_at < m_text.size() && m_text[m_at] != '"')
            {
                char c = m_text[m_at++];
                if (c == '\\')
                {
                    if (m_at >= m_text.size())
                        break;
                    const char e = m_text[m_at++];
                    c = e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : e;
                    if (e == 'u')
                    {
                        // Kept as '?': the file's strings are names, never read for their letters.
                        m_at = std::min(m_at + 4, m_text.size());
                        c = '?';
                    }
                }
                out.push_back(c);
            }
            if (m_at >= m_text.size())
                return Fail("a string not closed");
            ++m_at;
            return true;
        }

        bool ReadValue(Value& out, int depth)
        {
            if (depth > 32)
                return Fail("nested too deep");
            Skip();
            if (m_at >= m_text.size())
                return Fail("a value expected");
            const char c = m_text[m_at];
            if (c == '{')
            {
                ++m_at;
                out.kind = Value::Object;
                if (Eat('}'))
                    return true;
                do
                {
                    std::string key;
                    if (!ReadString(key))
                        return false;
                    if (!Eat(':'))
                        return Fail("':' expected");
                    Value v;
                    if (!ReadValue(v, depth + 1))
                        return false;
                    out.members.push_back({std::move(key), std::move(v)});
                } while (Eat(','));
                return Eat('}') || Fail("'}' expected");
            }
            if (c == '[')
            {
                ++m_at;
                out.kind = Value::Array;
                if (Eat(']'))
                    return true;
                do
                {
                    Value v;
                    if (!ReadValue(v, depth + 1))
                        return false;
                    out.items.push_back(std::move(v));
                } while (Eat(','));
                return Eat(']') || Fail("']' expected");
            }
            if (c == '"')
            {
                out.kind = Value::String;
                return ReadString(out.text);
            }
            for (const auto& [word, kind, value] : {std::tuple{"true", Value::Bool, true}, std::tuple{"false", Value::Bool, false},
                                                    std::tuple{"null", Value::Null, false}})
            {
                const std::string_view w = word;
                if (m_text.substr(m_at, w.size()) == w)
                {
                    m_at += w.size();
                    out.kind = kind;
                    out.boolean = value;
                    return true;
                }
            }
            const std::string number(m_text.substr(m_at, std::min<size_t>(64, m_text.size() - m_at)));
            char* end = nullptr;
            out.number = std::strtod(number.c_str(), &end);
            if (end == number.c_str())
                return Fail("a value expected");
            m_at += static_cast<size_t>(end - number.c_str());
            out.kind = Value::Number;
            return true;
        }

        std::string_view m_text;
        size_t m_at = 0;
    };
}
