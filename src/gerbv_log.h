#ifndef GERBV_LOG_H
#define GERBV_LOG_H
#include <string>
#include <print>

/** \file gerbv_log.h
    \brief Minimal logging sink for libgerbv, replacing GLib's g_log.

    The level bit values match the historical GLib log levels so the
    existing flag-based consumers (colors, prefixes) keep working after
    GLib is dropped from the library. */


/* DEBUG printing.  #define DEBUG 1 in config.h to use this fcn.
   DEBUG comes from the generated config.h; default it to 0 here so this
   header stays self-contained when used without config.h. */
#ifndef DEBUG
# define DEBUG 0
#endif
#define DPRINTF(...) do { if (DEBUG) std::println(__VA_ARGS__); } while (0)

enum gerbv_log_level {
    GERBV_LOG_ERROR = 1,
    GERBV_LOG_CRITICAL = 2,
    GERBV_LOG_MESSAGE = 4,
    GERBV_LOG_INFO = 8,
    GERBV_LOG_DEBUG = 16,
    GERBV_LOG_WARNING = 32,
    GERBV_LOG_FATAL_FLAG = 1 << 31,
};

typedef void (*gerbv_log_func)(void *user_data, int level,
			       const char *message);

/// Route log messages to <func>; NULL restores the default (stderr).
void gerbv_log_set_handler(gerbv_log_func func, void *user_data);

/// printf-style message emission; never blocks, never throws.
void gerbv_log_write(int level, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;

#ifdef __cplusplus

/// printf-style formatting into a std::string.
std::string gerbv_format(const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;

/// XML-escape text (& < > " ').
std::string gerbv_xml_escape(const char *text);

/// True when text is valid UTF-8 (NUL-terminated).
bool gerbv_is_utf8(const char *text);

/// Convert Latin-1 (ISO-8859-1) text to UTF-8.
std::string gerbv_latin1_to_utf8(const char *text);
#endif

#endif /* GERBV_LOG_H */