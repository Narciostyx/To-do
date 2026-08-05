#pragma once

#include "stdafx.h"

#include <cctype>

namespace todo::util
{
    namespace
    {
        inline std::string HtmlEscape(const std::string& s)
        {
            std::string out;
            out.reserve(s.size());
            for (char c : s)
            {
                switch (c)
                {
                    case '&': out += "&amp;"; break;
                    case '<': out += "&lt;"; break;
                    case '>': out += "&gt;"; break;
                    case '"': out += "&quot;"; break;
                    case '\'': out += "&#39;"; break;
                    default: out.push_back(c);
                }
            }
            return out;
        }

        // 链接 URL 安全过滤：只允许 http/https/mailto 与相对路径，
        // 杜绝 javascript: data: vbscript: 等危险协议（防 XSS）
        inline std::string SafeUrl(const std::string& url)
        {
            // 去除首尾空白
            const size_t b = url.find_first_not_of(" \t\r\n");
            if (b == std::string::npos) return "";
            const size_t e = url.find_last_not_of(" \t\r\n");
            const std::string u = url.substr(b, e - b + 1);
            // 不含 ':' 的视为相对路径，放行
            if (u.find(':') == std::string::npos) return u;
            // 协议前缀转小写比较
            std::string lower;
            lower.reserve(u.size());
            for (char c : u)
            {
                lower.push_back(static_cast<char>( std::tolower(static_cast<unsigned char>( c )) ));
            }
            if (lower.starts_with("http://") || lower.starts_with("https://") ||
                lower.starts_with("mailto:"))
            {
                return u;
            }
            return "";  // 危险协议：置空 href，点击无动作
        }

        // 在 text[pos..] 中查找链接 "[...](...)"，找到返回 true 并填充 link_text / url
        inline bool TryParseLink(const std::string& text, size_t pos, std::string& link_text,
            std::string& url, size_t& end)
        {
            if (text[pos] != '[') return false;
            size_t close = text.find(']', pos + 1);
            if (close == std::string::npos) return false;
            if (close + 1 >= text.size() || text[close + 1] != '(') return false;
            size_t paren = text.find(')', close + 2);
            if (paren == std::string::npos) return false;
            link_text = text.substr(pos + 1, close - pos - 1);
            url = text.substr(close + 2, paren - close - 2);
            end = paren + 1;
            return true;
        }
        std::string Inline(const std::string& text, size_t pos, size_t end)
        {
            std::string out;
            size_t i = pos;
            while (i < end)
            {
                char c = text[i];
                if (c == '[')
                {
                    // 尝试链接
                    std::string link_text, url;
                    size_t link_end = 0;
                    if (TryParseLink(text, i, link_text, url, link_end) &&
                        link_end <= end)
                    {
                        out += "<a href=\"";
                        out += HtmlEscape(SafeUrl(url));
                        out += "\">";
                        out += Inline(link_text, 0, link_text.size());
                        out += "</a>";
                        i = link_end;
                        continue;
                    }
                    out += "&#91;";  // 未成对 '[' 原样转义
                    ++i;
                    continue;
                }
                if (c == '*' || c == '_')
                {
                    // 统计连续标记字符数量
                    size_t n = 0;
                    while (i + n < end && text[i + n] == c) ++n;
                    // 尝试找闭合（同数量，且闭合后不紧跟同字符）
                    size_t search = i + n;
                    while (true)
                    {
                        size_t hit = text.find(std::string(n, c), search);
                        if (hit == std::string::npos || hit + n > end)
                        {
                            hit = std::string::npos;
                        }
                        if (hit == std::string::npos)
                        {
                            // 找不到闭合：输出原字符
                            for (size_t k = 0; k < n; ++k)
                            {
                                out += ( c == '*' ) ? "*" : "_";
                            }
                            i += n;
                            break;
                        }
                        // 闭合后面紧跟同字符则视为不闭合（如 *** 的中间）
                        if (hit + n < end && text[hit + n] == c)
                        {
                            search = hit + n;
                            continue;
                        }
                        // 找到闭合
                        std::string inner = Inline(text, i + n, hit);
                        if (n >= 3)
                        {
                            out += "<strong><em>" + inner + "</em></strong>";
                        }
                        else if (n == 2)
                        {
                            out += "<strong>" + inner + "</strong>";
                        }
                        else
                        {
                            out += "<em>" + inner + "</em>";
                        }
                        i = hit + n;
                        break;
                    }
                    continue;
                }
                // 普通字符：累积转义（单字符转义输出）
                out += HtmlEscape(std::string(1, c));
                ++i;
            }
            return out;
        }
        // 行内解析（递归支持粗体内斜体、链接内粗体等有限嵌套）
        std::string InlineRange(const std::string& text)
        {
            return Inline(text, 0, text.size());
        }

        // 从行首去除 "- " / "* " / "1. " 前缀，返回是否为任务清单
        struct ListItemInfo
        {
            bool is_list = false;
            bool is_task = false;
            bool task_checked = false;
            std::string content;  // 去除前缀后的内容（原始，未内联解析）
        };

        ListItemInfo ParseListItem(const std::string& line)
        {
            ListItemInfo info;
            size_t i = 0;
            // 有序：digits + ". "
            if (std::isdigit(static_cast<unsigned char>( line[0] )))
            {
                size_t j = 0;
                while (j < line.size() && std::isdigit(static_cast<unsigned char>(line[j]))) ++j;
                if (j < line.size() && line[j] == '.' && j + 1 < line.size() && line[j + 1] == ' ')
                {
                    info.is_list = true;
                    i = j + 2;
                }
            }
            // 无序：- / * + 空格
            if (!info.is_list && line.size() >= 2 &&
                ( line[0] == '-' || line[0] == '*' || line[0] == '+' ) &&
                line[1] == ' ')
            {
                info.is_list = true;
                i = 2;
            }
            if (!info.is_list) return info;
            std::string rest = line.substr(i);
            // 任务清单 - [ ] / - [x]
            if (rest.size() >= 5 && rest[0] == '[' &&
                ( rest[1] == ' ' || rest[1] == 'x' || rest[1] == 'X' ) &&
                rest[2] == ']' && rest[3] == ' ')
            {
                info.is_task = true;
                info.task_checked = ( rest[1] == 'x' || rest[1] == 'X' );
                info.content = rest.substr(4);
            }
            else
            {
                info.content = rest;
            }
            return info;
        }

        // 块级解析：行 → HTML
        std::string Blocks(const std::string& md)
        {
            std::ostringstream out;
            // 按行拆分（保留行尾 \r 清理）
            std::vector<std::string> lines;
            {
                std::istringstream ss(md);
                std::string line;
                while (std::getline(ss, line))
                {
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    lines.push_back(line);
                }
            }
            bool in_list = false;   // true: 当前在列表组内
            bool list_ordered = false;
            std::vector<std::string> para;  // 段落缓冲

            auto flush_para = [&]()
                {
                    if (!para.empty())
                    {
                        out << "<p>";
                        for (size_t k = 0; k < para.size(); ++k)
                        {
                            if (k > 0) out << "<br/>";
                            out << InlineRange(para[k]);
                        }
                        out << "</p>\n";
                        para.clear();
                    }
                };
            auto close_list = [&]()
                {
                    if (in_list)
                    {
                        out << ( list_ordered ? "</ol>\n" : "</ul>\n" );
                        in_list = false;
                    }
                };

            for (size_t line_idx = 0; line_idx < lines.size(); ++line_idx)
            {
                const auto& line = lines[line_idx];
                ListItemInfo li = ParseListItem(line);
                if (li.is_list)
                {
                    flush_para();
                    bool ordered = ( line[0] != '-' && line[0] != '*' && line[0] != '+' );
                    if (!in_list || ordered != list_ordered)
                    {
                        close_list();
                        out << ( ordered ? "<ol>\n" : "<ul>\n" );
                        in_list = true;
                        list_ordered = ordered;
                    }
                    out << "<li>";
                    if (li.is_task)
                    {
                        out << "<input type=\"checkbox\" data-line=\"" << line_idx << "\""
                            << ( li.task_checked ? " checked" : "" ) << "/> ";
                    }
                    out << InlineRange(li.content) << "</li>\n";
                    continue;
                }
                // 空行：关闭列表、结束段落
                bool blank = true;
                for (char c : line)
                {
                    if (!std::isspace(static_cast<unsigned char>( c ))) { blank = false; break; }
                }
                if (blank)
                {
                    close_list();
                    flush_para();
                    continue;
                }
                // 普通文本行 → 段落缓冲
                close_list();
                para.push_back(line);
            }
            close_list();
            flush_para();
            return out.str();
        }
    }

    std::string MarkdownToHtml(const std::string& md) { return Blocks(md); }
}