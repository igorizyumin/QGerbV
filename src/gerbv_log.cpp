// Logging sink implementation for libgerbv; see gerbv_log.h.
#include "gerbv_log.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <print>
#include <string>

namespace {

gerbv_log_func s_handler = nullptr;
void *s_user_data = nullptr;

const char *level_prefix(int level)
{
    if (level & GERBV_LOG_ERROR) {
	return "error: ";
    }
    if (level & GERBV_LOG_CRITICAL) {
	return "fatal: ";
    }
    if (level & GERBV_LOG_WARNING) {
	return "warning: ";
    }
    return "note: ";
}

void default_handler(void *, int level, const char *message)
{
    std::println(std::cerr, "{}{}", level_prefix(level), message ? message : "");
}

} // namespace

void gerbv_log_set_handler(gerbv_log_func func, void *user_data)
{
    s_handler = func;
    s_user_data = user_data;
}

void gerbv_log_write(int level, const char *fmt, ...)
{
    char buffer[4096];
    va_list args;

    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);

    if (s_handler) {
	s_handler(s_user_data, level, buffer);
    } else {
	default_handler(nullptr, level, buffer);
    }
}

std::string gerbv_format(const char *fmt, ...)
{
    char buffer[256];
    va_list args;

    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);

    size_t len = strlen(buffer);
    if (len + 1 < sizeof(buffer)) {
	return std::string(buffer, len);
    }

    std::string out(len, '\0');
    va_start(args, fmt);
    vsnprintf(out.data(), out.size() + 1, fmt, args);
    va_end(args);
    out.resize(strlen(out.c_str()));
    return out;
}

std::string gerbv_xml_escape(const char *text)
{
    static const struct {
	char ch;
	const char *entity;
    } kEntities[] = {
	{'&', "&amp;"},
	{'<', "&lt;"},
	{'>', "&gt;"},
	{'"', "&quot;"},
	{'\'', "&apos;"},
    };

    std::string out;
    for (const char *p = text; *p; p++) {
	bool escaped = false;
	for (const auto &entry : kEntities) {
	    if (*p == entry.ch) {
		out += entry.entity;
		escaped = true;
		break;
	    }
	}
	if (!escaped) {
	    out += *p;
	}
    }
    return out;
}

bool gerbv_is_utf8(const char *text)
{
    const unsigned char *p = reinterpret_cast<const unsigned char *>(text);
    while (*p) {
	unsigned char c = *p++;
	if (c < 0x80) {
	    continue;
	}
	int extra;
	unsigned int min;
	if ((c & 0xE0) == 0xC0) {
	    extra = 1;
	    min = 0x80;
	} else if ((c & 0xF0) == 0xE0) {
	    extra = 2;
	    min = 0x800;
	} else if ((c & 0xF8) == 0xF0) {
	    extra = 3;
	    min = 0x10000;
	} else {
	    return false;
	}
	unsigned int code = c & (0xFF >> (extra + 1));
	while (extra-- > 0) {
	    unsigned char cont = *p++;
	    if ((cont & 0xC0) != 0x80) {
		return false;
	    }
	    code = (code << 6) | (cont & 0x3F);
	}
	if (code < min || code > 0x10FFFF || (code & 0xFFFFF800) == 0xD800) {
	    return false;
	}
    }
    return true;
}

std::string gerbv_latin1_to_utf8(const char *text)
{
    std::string out;
    for (const unsigned char *p =
	    reinterpret_cast<const unsigned char *>(text); *p; p++) {
	if (*p < 0x80) {
	    out += static_cast<char>(*p);
	} else {
	    out += static_cast<char>(0xC0 | (*p >> 6));
	    out += static_cast<char>(0x80 | (*p & 0x3F));
	}
    }
    return out;
}