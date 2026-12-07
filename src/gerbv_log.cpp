// Logging sink implementation for libgerbv; see gerbv_log.h.
#include "gerbv_log.h"

#include <cstdarg>
#include <cstdio>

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
    std::fprintf(stderr, "%s%s\n", level_prefix(level),
		 message ? message : "");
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