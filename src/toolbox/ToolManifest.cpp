// ============================================================
// AirUI - ToolManifest.cpp
// 极简 JSON 子集解析，只服务于工具插件清单。
//
// 为什么不用现成的 JSON 库：清单只有十来个键，而且必须在无第三方依赖
// 的 Linux 门禁里编译。这里刻意不做通用 DOM，只按已知键取值、其余
// 整段跳过，未知字段因此天然兼容。
// ============================================================
#include "toolbox/ToolManifest.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace arecord {
namespace toolbox {

namespace {

constexpr int kMaxDepth = 32;

void AppendUtf8(std::string& out, unsigned cp)
{
    if (cp <= 0x7F) {
        out += static_cast<char>(cp);
    } else if (cp <= 0x7FF) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp <= 0xFFFF) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

int HexValue(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

class Cursor
{
public:
    Cursor(const char* text, size_t size)
        : m_p(text), m_begin(text), m_end(text + size) {}

    bool Fail(const char* why)
    {
        if (!m_error.empty()) return false;
        char head[64] = {0};
        const long long off = static_cast<long long>(m_p - m_begin);
        std::snprintf(head, sizeof(head), "manifest 第 %lld 字节: ", off);
        m_error = std::string(head) + why;
        return false;
    }

    const std::string& Error() const { return m_error; }
    bool AtEnd() const { return m_p >= m_end; }
    char Peek() const { return m_p < m_end ? *m_p : '\0'; }
    void Advance() { if (m_p < m_end) ++m_p; }

    void SkipWs()
    {
        while (m_p < m_end) {
            const char c = *m_p;
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++m_p;
            else break;
        }
    }

    bool Expect(char want, const char* what)
    {
        SkipWs();
        if (Peek() != want) return Fail(what);
        Advance();
        return true;
    }

    bool ParseString(std::string& out)
    {
        SkipWs();
        if (Peek() != '"') return Fail("期望字符串");
        Advance();

        std::string value;
        while (true) {
            if (AtEnd()) return Fail("字符串未闭合");
            const char c = *m_p;
            if (c == '"') { Advance(); break; }
            if (static_cast<unsigned char>(c) < 0x20) return Fail("字符串含控制字符");
            if (c != '\\') { value += c; Advance(); continue; }

            Advance();   // consume backslash
            if (AtEnd()) return Fail("转义未闭合");
            const char esc = *m_p;
            Advance();
            switch (esc) {
            case '"':  value += '"';  break;
            case '\\': value += '\\'; break;
            case '/':  value += '/';  break;
            case 'b':  value += '\b'; break;
            case 'f':  value += '\f'; break;
            case 'n':  value += '\n'; break;
            case 'r':  value += '\r'; break;
            case 't':  value += '\t'; break;
            case 'u': {
                unsigned cp = 0;
                if (!ReadHex4(cp)) return false;
                // 代理对：高代理后面必须是 \uDC00..\uDFFF。
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    if (AtEnd() || *m_p != '\\') return Fail("代理对不完整");
                    Advance();
                    if (AtEnd() || *m_p != 'u') return Fail("代理对不完整");
                    Advance();
                    unsigned low = 0;
                    if (!ReadHex4(low)) return false;
                    if (low < 0xDC00 || low > 0xDFFF) return Fail("代理对低位非法");
                    cp = 0x10000u + ((cp - 0xD800u) << 10) + (low - 0xDC00u);
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    return Fail("孤立代理项");
                }
                AppendUtf8(value, cp);
                break;
            }
            default:
                return Fail("未知转义");
            }
        }
        out = std::move(value);
        return true;
    }

    bool ParseInt(long long& out)
    {
        SkipWs();
        const char* start = m_p;
        if (Peek() == '-') Advance();
        if (!(Peek() >= '0' && Peek() <= '9')) return Fail("期望整数");
        while (Peek() >= '0' && Peek() <= '9') Advance();
        out = std::strtoll(start, nullptr, 10);
        return true;
    }

    bool ParseBool(bool& out)
    {
        SkipWs();
        if (m_end - m_p >= 4 && std::strncmp(m_p, "true", 4) == 0) {
            m_p += 4; out = true; return true;
        }
        if (m_end - m_p >= 5 && std::strncmp(m_p, "false", 5) == 0) {
            m_p += 5; out = false; return true;
        }
        return Fail("期望 true / false");
    }

    // 跳过任意值（未知字段 / 未知嵌套）。
    bool SkipValue()
    {
        if (++m_depth > kMaxDepth) return Fail("嵌套过深");
        SkipWs();
        const char c = Peek();
        bool ok = false;
        if (c == '"') {
            std::string ignored;
            ok = ParseString(ignored);
        } else if (c == '{') {
            ok = SkipObject();
        } else if (c == '[') {
            ok = SkipArray();
        } else if (c == 't' || c == 'f') {
            bool ignored = false;
            ok = ParseBool(ignored);
        } else if (c == 'n') {
            ok = SkipLiteral("null");
        } else {
            long long ignored = 0;
            ok = ParseInt(ignored);
        }
        --m_depth;
        return ok;
    }

    bool SkipObject()
    {
        if (!Expect('{', "期望对象")) return false;
        SkipWs();
        if (Peek() == '}') { Advance(); return true; }
        while (true) {
            std::string key;
            if (!ParseString(key)) return false;
            if (!Expect(':', "期望 ':'")) return false;
            if (!SkipValue()) return false;
            SkipWs();
            if (Peek() == ',') { Advance(); continue; }
            if (Peek() == '}') { Advance(); return true; }
            return Fail("对象未闭合");
        }
    }

    bool SkipArray()
    {
        if (!Expect('[', "期望数组")) return false;
        SkipWs();
        if (Peek() == ']') { Advance(); return true; }
        while (true) {
            if (!SkipValue()) return false;
            SkipWs();
            if (Peek() == ',') { Advance(); continue; }
            if (Peek() == ']') { Advance(); return true; }
            return Fail("数组未闭合");
        }
    }

    bool ParseStringArray(std::vector<std::string>& out)
    {
        if (++m_depth > kMaxDepth) return Fail("嵌套过深");
        const bool ok = ParseStringArrayBody(out);
        --m_depth;
        return ok;
    }

private:
    bool ReadHex4(unsigned& out)
    {
        if (m_end - m_p < 4) return Fail("\\u 需要 4 位十六进制");
        unsigned value = 0;
        for (int i = 0; i < 4; ++i) {
            const int digit = HexValue(*m_p);
            if (digit < 0) return Fail("\\u 需要 4 位十六进制");
            value = (value << 4) | static_cast<unsigned>(digit);
            ++m_p;
        }
        out = value;
        return true;
    }

    bool SkipLiteral(const char* literal)
    {
        const size_t len = std::strlen(literal);
        if (static_cast<size_t>(m_end - m_p) < len ||
            std::strncmp(m_p, literal, len) != 0) {
            return Fail("非法字面量");
        }
        m_p += len;
        return true;
    }

    bool ParseStringArrayBody(std::vector<std::string>& out)
    {
        if (!Expect('[', "期望字符串数组")) return false;
        SkipWs();
        if (Peek() == ']') { Advance(); return true; }
        while (true) {
            std::string item;
            if (!ParseString(item)) return false;
            out.push_back(std::move(item));
            SkipWs();
            if (Peek() == ',') { Advance(); continue; }
            if (Peek() == ']') { Advance(); return true; }
            return Fail("字符串数组未闭合");
        }
    }

    const char* m_p;
    const char* m_begin;
    const char* m_end;
    int         m_depth = 0;
    std::string m_error;
};

bool ContextFromName(const std::string& name, AiruiContext& out)
{
    if (name == "ui")      { out = AIRUI_CTX_UI;      return true; }
    if (name == "service") { out = AIRUI_CTX_SERVICE; return true; }
    return false;
}

// 清单解析器：把「游标 + 各字段的子解析」收进一个对象，避免一长串
// 自由函数共享同一个命名空间。对外仍只有 ToolManifest::Parse。
class Parser
{
public:
    bool Parse(const char* utf8, ToolManifest& out, std::string& error);

private:
    bool ParseLoad(Cursor& c, ToolContextDecl& decl);
    bool ParseRequires(Cursor& c, ToolContextDecl& decl);
    bool ParseContextDecl(Cursor& c, ToolContextDecl& decl);
    bool ParseContexts(Cursor& c, ToolManifest& out);
    bool ParseNav(Cursor& c, ToolManifest& out);
};

bool Parser::ParseLoad(Cursor& c, ToolContextDecl& decl)
{
    if (!c.Expect('{', "contexts[].load 期望对象")) return false;
    c.SkipWs();
    if (c.Peek() == '}') { c.Advance(); return true; }
    while (true) {
        std::string key;
        if (!c.ParseString(key)) return false;
        if (!c.Expect(':', "期望 ':'")) return false;
        if (key == "mode") {
            std::string modeName;
            if (!c.ParseString(modeName)) return false;
            if (modeName == "eager")           decl.mode = AIRUI_LOAD_EAGER;
            else if (modeName == "lazy")       decl.mode = AIRUI_LOAD_LAZY;
            else if (modeName == "background") decl.mode = AIRUI_LOAD_BACKGROUND;
            else return c.Fail("load.mode 只能是 eager / lazy / background");
        } else if (key == "persistent") {
            if (!c.ParseBool(decl.persistent)) return false;
        } else {
            if (!c.SkipValue()) return false;
        }
        c.SkipWs();
        if (c.Peek() == ',') { c.Advance(); continue; }
        if (c.Peek() == '}') { c.Advance(); return true; }
        return c.Fail("load 对象未闭合");
    }
}

bool Parser::ParseRequires(Cursor& c, ToolContextDecl& decl)
{
    std::vector<std::string> names;
    if (!c.ParseStringArray(names)) return false;
    for (const std::string& name : names) {
        const uint32_t bit = CapsFromName(name);
        if (bit == 0) return c.Fail("requires 出现未知能力名");
        decl.requiredCaps |= bit;
    }
    return true;
}

bool Parser::ParseContextDecl(Cursor& c, ToolContextDecl& decl)
{
    if (!c.Expect('{', "contexts[] 元素必须是对象或字符串")) return false;
    bool haveName = false;
    bool haveMode = false;
    // 默认时机在知道上下文之后确定：ui 默认 lazy，service 默认 eager。
    decl.mode = AIRUI_LOAD_LAZY;

    c.SkipWs();
    if (c.Peek() == '}') return c.Fail("contexts[] 元素为空");

    while (true) {
        std::string key;
        if (!c.ParseString(key)) return false;
        if (!c.Expect(':', "期望 ':'")) return false;
        if (key == "name") {
            std::string name;
            if (!c.ParseString(name)) return false;
            if (!ContextFromName(name, decl.context)) return c.Fail("contexts[].name 只能是 ui / service");
            haveName = true;
        } else if (key == "requires") {
            if (!ParseRequires(c, decl)) return false;
        } else if (key == "load") {
            if (!ParseLoad(c, decl)) return false;
            haveMode = true;
        } else {
            if (!c.SkipValue()) return false;
        }
        c.SkipWs();
        if (c.Peek() == ',') { c.Advance(); continue; }
        if (c.Peek() == '}') { c.Advance(); break; }
        return c.Fail("contexts[] 元素未闭合");
    }

    if (!haveName) return c.Fail("contexts[] 元素缺少 name");
    if (!haveMode) decl.mode = (decl.context == AIRUI_CTX_SERVICE) ? AIRUI_LOAD_EAGER
                                                                  : AIRUI_LOAD_LAZY;
    // 后台采集必须随服务启动，声明 lazy 视为清单错误而不是静默改写。
    if (decl.context == AIRUI_CTX_SERVICE && decl.mode == AIRUI_LOAD_LAZY) {
        return c.Fail("service 上下文不接受 lazy");
    }
    return true;
}

bool Parser::ParseContexts(Cursor& c, ToolManifest& out)
{
    if (!c.Expect('[', "contexts 期望数组")) return false;
    c.SkipWs();
    if (c.Peek() == ']') return c.Fail("contexts 不能为空");

    while (true) {
        c.SkipWs();
        ToolContextDecl decl;
        if (c.Peek() == '"') {
            // 简写形式：["ui"] / ["service"]
            std::string name;
            if (!c.ParseString(name)) return false;
            if (!ContextFromName(name, decl.context)) return c.Fail("contexts[] 只能是 ui / service");
            decl.mode = (decl.context == AIRUI_CTX_SERVICE) ? AIRUI_LOAD_EAGER
                                                            : AIRUI_LOAD_LAZY;
        } else {
            if (!ParseContextDecl(c, decl)) return false;
        }
        if (out.FindContext(decl.context)) return c.Fail("contexts 出现重复项");
        out.contexts.push_back(decl);

        c.SkipWs();
        if (c.Peek() == ',') { c.Advance(); continue; }
        if (c.Peek() == ']') { c.Advance(); return true; }
        return c.Fail("contexts 数组未闭合");
    }
}

bool Parser::ParseNav(Cursor& c, ToolManifest& out)
{
    if (!c.Expect('{', "nav 期望对象")) return false;
    c.SkipWs();
    if (c.Peek() == '}') { c.Advance(); return true; }
    while (true) {
        std::string key;
        if (!c.ParseString(key)) return false;
        if (!c.Expect(':', "期望 ':'")) return false;
        if (key == "group") {
            if (!c.ParseString(out.navGroup)) return false;
        } else if (key == "label") {
            if (!c.ParseString(out.navLabel)) return false;
        } else if (key == "order") {
            long long order = 0;
            if (!c.ParseInt(order)) return false;
            out.navOrder = static_cast<int>(order);
        } else {
            if (!c.SkipValue()) return false;
        }
        c.SkipWs();
        if (c.Peek() == ',') { c.Advance(); continue; }
        if (c.Peek() == '}') { c.Advance(); return true; }
        return c.Fail("nav 对象未闭合");
    }
}

bool Parser::Parse(const char* utf8, ToolManifest& out, std::string& error)
{
    error.clear();
    if (!utf8) {
        error = "manifest 为空指针";
        return false;
    }

    Cursor c(utf8, std::strlen(utf8));
    ToolManifest parsed;

    if (!c.Expect('{', "manifest 顶层必须是对象")) {
        error = c.Error();
        return false;
    }

    c.SkipWs();
    if (c.Peek() == '}') {
        error = "manifest 是空对象";
        return false;
    }

    while (true) {
        std::string key;
        if (!c.ParseString(key)) { error = c.Error(); return false; }
        if (!c.Expect(':', "期望 ':'")) { error = c.Error(); return false; }

        if (key == "schema") {
            long long value = 0;
            if (!c.ParseInt(value)) { error = c.Error(); return false; }
            parsed.schema = static_cast<int>(value);
        } else if (key == "abi") {
            long long value = 0;
            if (!c.ParseInt(value)) { error = c.Error(); return false; }
            parsed.abi = static_cast<uint32_t>(value);
        } else if (key == "id") {
            if (!c.ParseString(parsed.id)) { error = c.Error(); return false; }
        } else if (key == "name") {
            if (!c.ParseString(parsed.name)) { error = c.Error(); return false; }
        } else if (key == "version") {
            if (!c.ParseString(parsed.version)) { error = c.Error(); return false; }
        } else if (key == "contexts") {
            if (!ParseContexts(c, parsed)) { error = c.Error(); return false; }
        } else if (key == "nav") {
            if (!ParseNav(c, parsed)) { error = c.Error(); return false; }
        } else if (key == "commands") {
            if (!c.ParseStringArray(parsed.commands)) { error = c.Error(); return false; }
        } else {
            if (!c.SkipValue()) { error = c.Error(); return false; }
        }

        c.SkipWs();
        if (c.Peek() == ',') { c.Advance(); continue; }
        if (c.Peek() == '}') { c.Advance(); break; }
        error = "manifest 顶层对象未闭合";
        return false;
    }

    c.SkipWs();
    if (!c.AtEnd()) {
        error = "manifest 尾部有多余内容";
        return false;
    }

    if (parsed.schema != 1) { error = "manifest schema 只支持 1"; return false; }
    if (parsed.id.empty())  { error = "manifest 缺少 id"; return false; }
    if (parsed.version.empty()) { error = "manifest 缺少 version"; return false; }
    if (parsed.abi == 0)    { error = "manifest 缺少 abi"; return false; }
    if (parsed.contexts.empty()) { error = "manifest 没有声明 contexts"; return false; }

    out = std::move(parsed);
    return true;
}

} // namespace

uint32_t CapsFromName(const std::string& name)
{
    if (name == "log")            return AIRUI_TOOL_CAP_LOG;
    if (name == "alloc")          return AIRUI_TOOL_CAP_ALLOC;
    if (name == "ipc")            return AIRUI_TOOL_CAP_IPC;
    if (name == "toast")          return AIRUI_TOOL_CAP_TOAST;
    if (name == "timer")          return AIRUI_TOOL_CAP_TIMER;
    if (name == "config")         return AIRUI_TOOL_CAP_CONFIG;
    if (name == "invalidate")     return AIRUI_TOOL_CAP_INVALIDATE;
    if (name == "notify_refresh") return AIRUI_TOOL_CAP_NOTIFY_REFRESH;
    if (name == "peer")           return AIRUI_TOOL_CAP_PEER;
    if (name == "db")             return AIRUI_TOOL_CAP_DB;
    return 0;
}

const char* ContextName(AiruiContext context)
{
    switch (context) {
    case AIRUI_CTX_UI:      return "ui";
    case AIRUI_CTX_SERVICE: return "service";
    }
    return "unknown";
}

const char* LoadModeName(AiruiLoadMode mode)
{
    switch (mode) {
    case AIRUI_LOAD_EAGER:      return "eager";
    case AIRUI_LOAD_LAZY:       return "lazy";
    case AIRUI_LOAD_BACKGROUND: return "background";
    }
    return "unknown";
}

bool ToolManifest::HasContext(AiruiContext context) const
{
    return FindContext(context) != nullptr;
}

const ToolContextDecl* ToolManifest::FindContext(AiruiContext context) const
{
    for (const ToolContextDecl& decl : contexts) {
        if (decl.context == context) return &decl;
    }
    return nullptr;
}

uint32_t ToolManifest::RequiresFor(AiruiContext context) const
{
    const ToolContextDecl* decl = FindContext(context);
    return decl ? decl->requiredCaps : 0u;
}

bool ToolManifest::Parse(const char* utf8, ToolManifest& out, std::string& error)
{
    Parser parser;
    return parser.Parse(utf8, out, error);
}

} // namespace toolbox
} // namespace arecord
